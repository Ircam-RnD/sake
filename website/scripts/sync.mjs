// Imports the content shared with the rest of the repository (manual and icon) into the website.
// The generated files are ignored by git (see ../.gitignore): docs/ and resources/ remain the single sources.

import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const websiteDir = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const repositoryDir = path.resolve(websiteDir, '..');
const docsDir = path.join(repositoryDir, 'docs');
const resourcesDir = path.join(repositoryDir, 'resources');
const mediaDir = path.join(websiteDir, 'public', 'media', 'generated');
const assetsDir = path.join(websiteDir, 'src', 'assets', 'generated');
const manualFile = path.join(websiteDir, 'src', 'content', 'docs', 'manual.md');

function copyFile(source, destination) {
	fs.mkdirSync(path.dirname(destination), { recursive: true });
	fs.copyFileSync(source, destination);
}

fs.rmSync(mediaDir, { recursive: true, force: true });
fs.rmSync(assetsDir, { recursive: true, force: true });

// The icon: the favicon (served from public/media) and the logo and the image of the home page (processed by Astro,
// with hashed URLs that do not depend on the base path)
copyFile(path.join(resourcesDir, 'icon.png'), path.join(mediaDir, 'icon.png'));
copyFile(path.join(resourcesDir, 'icon.png'), path.join(assetsDir, 'icon.png'));

// Images of the manual (docs/images, if any), with paths relative to the /manual/ page
const imagesDir = path.join(docsDir, 'images');
if (fs.existsSync(imagesDir)) {
	fs.cpSync(imagesDir, path.join(mediaDir, 'manual'), { recursive: true });
}

// Manual: the title is replaced by the title of the page, and the links of the images are relative to the /manual/ page
const manual = fs.readFileSync(path.join(docsDir, 'Sake-Manual.md'), 'utf8');
const start = manual.search(/^## 1\. /m);
if (start < 0) {
	throw new Error('The first section of the manual cannot be found in docs/Sake-Manual.md');
}
const introduction = manual
	.slice(0, start)
	.replace(/^# .*$/m, '')
	.trim();
const body = manual.slice(start).replace(/(\]\(|src=")images\//g, '$1../media/generated/manual/');

const header = `---
title: Manual
description: User manual of Sake, the documentation server for AI assistants.
editUrl: https://github.com/Ircam-RnD/sake/edit/main/docs/Sake-Manual.md
---

`;

fs.mkdirSync(path.dirname(manualFile), { recursive: true });
fs.writeFileSync(manualFile, header + introduction + '\n\n' + body);
console.log(`Website synchronized with ${path.relative(process.cwd(), repositoryDir) || '.'}`);
