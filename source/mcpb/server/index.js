#!/usr/bin/env node
// Sake for Claude Desktop: relays the MCP messages of the standard input (newline-delimited JSON-RPC) to the HTTP
// server of the Sake application, whose URL is read from its discovery file, and writes the responses to the standard
// output. If Sake is not running, the bridge launches it and waits for its server, like sake-cli mcp. The
// script has no dependency, so that it runs with the Node.js of Claude Desktop (fetch requires Node.js 18).
//
// Environment variables: SAKE_DISCOVERY_FILE replaces the discovery file of the data directory (for the tests),
// SAKE_NO_LAUNCH disables the launch of the application, and SAKE_APPLICATION gives the executable of the application
// on Windows and Linux (the locations of the installers are searched otherwise).

'use strict';

const childProcess = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const readline = require('node:readline');

const internalError = -32603;
const launchTimeoutMs = 30000;

// Gets the discovery file written by Sake while it runs (server.json in its data directory)
function getDiscoveryFile() {
  if (process.env.SAKE_DISCOVERY_FILE) {
    return process.env.SAKE_DISCOVERY_FILE;
  }
  switch (process.platform) {
    case 'darwin':
      return path.join(os.homedir(), 'Library', 'Application Support', 'Sake', 'server.json');
    case 'win32':
      return path.join(process.env.APPDATA || path.join(os.homedir(), 'AppData', 'Roaming'), 'Sake', 'server.json');
    default:
      return path.join(os.homedir(), '.config', 'Sake', 'server.json');
  }
}

// Finds the URL of the running server (a discovery file whose status URL does not answer is ignored)
async function findServerUrl() {
  let discovery;
  try {
    discovery = JSON.parse(fs.readFileSync(getDiscoveryFile(), 'utf8'));
  } catch {
    return null;
  }
  if (!discovery || typeof discovery.url !== 'string' || typeof discovery.statusUrl !== 'string') {
    return null;
  }
  try {
    const response = await fetch(discovery.statusUrl, { signal: AbortSignal.timeout(2000) });
    return response.ok ? discovery.url : null;
  } catch {
    return null;
  }
}

// Gets the executables of the application where the installers put it (Windows and Linux)
function getApplicationCandidates() {
  if (process.env.SAKE_APPLICATION) {
    return [process.env.SAKE_APPLICATION];
  }
  if (process.platform === 'win32') {
    const roots = [process.env.ProgramFiles, process.env['ProgramFiles(x86)'], process.env.LOCALAPPDATA && path.join(process.env.LOCALAPPDATA, 'Programs')];
    return roots.filter(Boolean).map((root) => path.join(root, 'Sake', 'Sake.exe'));
  }
  return ['/opt/Sake/Sake', path.join(os.homedir(), '.local', 'opt', 'Sake', 'Sake')];
}

// Launches the application in the background: with its bundle identifier on macOS, and with the executable installed
// by the installers on Windows and Linux
function launchApplication() {
  if (process.env.SAKE_NO_LAUNCH) {
    return false;
  }
  try {
    if (process.platform === 'darwin') {
      const result = childProcess.spawnSync('/usr/bin/open', ['-g', '-b', 'fr.ircam.sake'], { stdio: 'ignore', timeout: 10000 });
      return result.status === 0;
    }
    const executable = getApplicationCandidates().find((candidate) => fs.existsSync(candidate));
    if (!executable) {
      return false;
    }
    const child = childProcess.spawn(executable, [], { detached: true, stdio: 'ignore', windowsHide: true });
    child.on('error', () => {});
    child.unref();
    return true;
  } catch {
    return false;
  }
}

function sleep(durationMs) {
  return new Promise((resolve) => setTimeout(resolve, durationMs));
}

// The state of the launch: 'none' (not launched since the server was last found), 'started', or 'failed'
let launchState = 'none';
let serverUrl = null;
let pendingSearch = null;

// Searches the server, and launches it and waits for it if it is not running (once until a server is found)
async function searchServer() {
  let url = await findServerUrl();
  if (!url && launchState === 'none') {
    launchState = launchApplication() ? 'started' : 'failed';
    const deadline = Date.now() + launchTimeoutMs;
    while (launchState === 'started' && !url && Date.now() < deadline) {
      await sleep(250);
      url = await findServerUrl();
    }
  }
  if (url) {
    launchState = 'none';
  }
  return url;
}

// Gets the URL of the server (the messages received during a search share the search)
function getServerUrl(shouldSearchAgain) {
  if (serverUrl && !shouldSearchAgain) {
    return Promise.resolve(serverUrl);
  }
  if (!pendingSearch) {
    pendingSearch = searchServer().then((url) => {
      serverUrl = url;
      pendingSearch = null;
      return url;
    });
  }
  return pendingSearch;
}

function getUnavailableMessage() {
  switch (launchState) {
    case 'started':
      return 'Sake has been started but its server does not answer: check the state of the server in the menu of Sake, then try again.';
    case 'failed':
      return 'Sake is not running and cannot be started: install and start the Sake application, then try again.';
    default:
      return 'Sake is not running: start the Sake application, then try again.';
  }
}

// Relays a message to the server and returns the response (null if the message has no response)
async function relay(line) {
  let message;
  try {
    message = JSON.parse(line);
  } catch {
    message = undefined;
  }
  // The notifications and the responses of the client have no response (a message that is not valid JSON is answered
  // by the server with a parse error)
  const isObject = message !== null && typeof message === 'object' && !Array.isArray(message);
  const expectsResponse = !isObject || ('id' in message && 'method' in message);
  const id = isObject && (typeof message.id === 'string' || Number.isInteger(message.id)) ? message.id : null;
  const createError = (text) => (expectsResponse ? { jsonrpc: '2.0', id, error: { code: internalError, message: text } } : null);

  // The URL is searched again when the server cannot be reached, since it may have been restarted on another port
  for (let attempt = 0; attempt < 2; ++attempt) {
    const url = await getServerUrl(attempt > 0);
    if (!url) {
      break;
    }
    let response;
    try {
      response = await fetch(url, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json', Accept: 'application/json, text/event-stream' },
        body: line,
      });
    } catch {
      continue;
    }
    const body = await response.text();
    if (body.length === 0) {
      return null;
    }
    try {
      return JSON.parse(body);
    } catch {
      return createError(`The server of Sake answered with the HTTP status ${response.status}.`);
    }
  }
  return createError(getUnavailableMessage());
}

// The messages are relayed concurrently (the responses are identified by the identifiers of the requests)
const input = readline.createInterface({ input: process.stdin, crlfDelay: Infinity });
input.on('line', (line) => {
  if (line.trim().length === 0) {
    return;
  }
  relay(line)
    .then((response) => {
      if (response) {
        process.stdout.write(`${JSON.stringify(response)}\n`);
      }
    })
    .catch((error) => {
      process.stderr.write(`Sake: ${error}\n`);
    });
});
