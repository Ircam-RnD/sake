// Tests of the extension of Claude Desktop (Sake.mcpb): the manifest, the archive, and the bridge of server/index.js,
// run with a fake MCP server on the loopback interface (node --test). SAKE_MCPB_DIRECTORY is the directory of the
// files of the extension built by CMake, and SAKE_MCPB_FILE the archive.

'use strict';

const assert = require('node:assert');
const childProcess = require('node:child_process');
const fs = require('node:fs');
const http = require('node:http');
const os = require('node:os');
const path = require('node:path');
const test = require('node:test');

const directory = process.env.SAKE_MCPB_DIRECTORY || path.join(__dirname, '..', 'source', 'mcpb');
const script = path.join(directory, 'server', 'index.js');

// Starts a fake server: /status answers, and /mcp answers the requests with their method
function startServer() {
  const server = http.createServer((request, response) => {
    if (request.method === 'GET' && request.url === '/status') {
      response.writeHead(200, { 'Content-Type': 'application/json' });
      response.end(JSON.stringify({ ready: true }));
      return;
    }
    let body = '';
    request.on('data', (chunk) => {
      body += chunk;
    });
    request.on('end', () => {
      let message;
      try {
        message = JSON.parse(body);
      } catch {
        response.writeHead(400, { 'Content-Type': 'application/json' });
        response.end(JSON.stringify({ jsonrpc: '2.0', id: null, error: { code: -32700, message: 'Parse error' } }));
        return;
      }
      if (!('id' in message)) {
        response.writeHead(202);
        response.end();
        return;
      }
      response.writeHead(200, { 'Content-Type': 'application/json' });
      response.end(JSON.stringify({ jsonrpc: '2.0', id: message.id, result: { method: message.method } }));
    });
  });
  return new Promise((resolve) => {
    server.listen(0, '127.0.0.1', () => resolve(server));
  });
}

// Runs the bridge with messages and returns the responses
function runBridge(discoveryFile, messages, environment = { SAKE_NO_LAUNCH: '1' }) {
  return new Promise((resolve, reject) => {
    const bridge = childProcess.spawn(process.execPath, [script], {
      env: { ...process.env, SAKE_DISCOVERY_FILE: discoveryFile, ...environment },
      stdio: ['pipe', 'pipe', 'inherit'],
    });
    let output = '';
    bridge.stdout.on('data', (chunk) => {
      output += chunk;
    });
    bridge.on('error', reject);
    bridge.on('close', () => {
      const lines = output.split('\n').filter((line) => line.length > 0);
      resolve(lines.map((line) => JSON.parse(line)));
    });
    bridge.stdin.end(messages.map((message) => `${message}\n`).join(''));
  });
}

function writeDiscoveryFile(port) {
  const file = path.join(fs.mkdtempSync(path.join(os.tmpdir(), 'sake-bundle-')), 'server.json');
  fs.writeFileSync(file, JSON.stringify({ version: '0.1.0', pid: process.pid, url: `http://127.0.0.1:${port}/mcp`, statusUrl: `http://127.0.0.1:${port}/status` }));
  return file;
}

test('Manifest', () => {
  const manifest = JSON.parse(fs.readFileSync(path.join(directory, process.env.SAKE_MCPB_DIRECTORY ? 'manifest.json' : 'manifest.json.in'), 'utf8'));
  assert.strictEqual(manifest.manifest_version, '0.3');
  assert.strictEqual(manifest.name, 'sake');
  if (process.env.SAKE_MCPB_DIRECTORY) {
    assert.match(manifest.version, /^\d+\.\d+\.\d+$/);
  }
  assert.ok(manifest.description && manifest.author && manifest.author.name);
  assert.strictEqual(manifest.server.type, 'node');
  assert.ok(fs.existsSync(path.join(directory, manifest.server.entry_point)));
  if (process.env.SAKE_MCPB_DIRECTORY) {
    assert.ok(fs.existsSync(path.join(directory, manifest.icon)));
  }
  assert.deepStrictEqual(manifest.server.mcp_config.args, ['${__dirname}/server/index.js']);
  assert.deepStrictEqual(manifest.tools.map((tool) => tool.name), ['search_docs', 'load_docs']);
});

test('Archive', { skip: !process.env.SAKE_MCPB_FILE }, () => {
  // The extension is a zip archive (local file header signature)
  const header = fs.readFileSync(process.env.SAKE_MCPB_FILE).subarray(0, 4);
  assert.deepStrictEqual([...header], [0x50, 0x4b, 0x03, 0x04]);
});

test('Relay', async () => {
  const server = await startServer();
  try {
    const discoveryFile = writeDiscoveryFile(server.address().port);
    const responses = await runBridge(discoveryFile, [
      JSON.stringify({ jsonrpc: '2.0', id: 1, method: 'initialize', params: {} }),
      JSON.stringify({ jsonrpc: '2.0', method: 'notifications/initialized' }),
      '',
      JSON.stringify({ jsonrpc: '2.0', id: 'b', method: 'tools/list' }),
      '{invalid',
    ]);
    // The notification has no response, the other messages have one response each (in any order)
    assert.strictEqual(responses.length, 3);
    const byId = new Map(responses.map((response) => [response.id, response]));
    assert.strictEqual(byId.get(1).result.method, 'initialize');
    assert.strictEqual(byId.get('b').result.method, 'tools/list');
    assert.strictEqual(byId.get(null).error.code, -32700);
  } finally {
    server.close();
  }
});

test('Server Not Running', async () => {
  // A discovery file whose server does not answer is ignored, as a missing discovery file
  const server = await startServer();
  const port = server.address().port;
  await new Promise((resolve) => server.close(resolve));
  for (const discoveryFile of [writeDiscoveryFile(port), path.join(os.tmpdir(), 'sake-missing', 'server.json')]) {
    const responses = await runBridge(discoveryFile, [JSON.stringify({ jsonrpc: '2.0', id: 'a', method: 'ping' }), JSON.stringify({ jsonrpc: '2.0', method: 'notifications/initialized' })]);
    assert.strictEqual(responses.length, 1);
    assert.strictEqual(responses[0].id, 'a');
    assert.strictEqual(responses[0].error.code, -32603);
    assert.match(responses[0].error.message, /not running/);
  }
});

test('Application Not Installed', { skip: process.platform === 'darwin' }, async () => {
  // On Windows and Linux, the bridge launches the executable of the installers (SAKE_APPLICATION replaces it)
  const missing = path.join(os.tmpdir(), 'sake-missing', 'Sake');
  const responses = await runBridge(path.join(os.tmpdir(), 'sake-missing', 'server.json'), [JSON.stringify({ jsonrpc: '2.0', id: 1, method: 'ping' })], { SAKE_APPLICATION: missing });
  assert.strictEqual(responses.length, 1);
  assert.match(responses[0].error.message, /cannot be started/);
});
