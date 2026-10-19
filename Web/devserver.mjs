// Local development server for the WebAssembly build. Listens on 127.0.0.1 unless another address is given.
//
// Usage: node devserver.mjs <build folder> [port] [address]
// Pass 0.0.0.0 (or one of this machine's addresses) as the address to reach it from other computers.
// Set SURREAL_GAME_DIR to a game folder to serve it at /game/ for index.html?dev. Anyone who can reach
// the server can then download those files.

import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';

const root = path.resolve(process.argv[2] || '.');
const port = Number(process.argv[3] || 8080);
const host = process.argv[4] || '127.0.0.1';
const gameDir = process.env.SURREAL_GAME_DIR ? path.resolve(process.env.SURREAL_GAME_DIR) : null;

const contentTypes = {
	'.html': 'text/html; charset=utf-8',
	'.js': 'text/javascript',
	'.mjs': 'text/javascript',
	'.wasm': 'application/wasm',
	'.json': 'application/json',
};

function listFiles(dir, prefix) {
	let result = [];
	for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
		if (entry.name.startsWith('.')) // Hidden files and folders such as .git
			continue;
		const relativePath = prefix ? prefix + '/' + entry.name : entry.name;
		if (entry.isDirectory())
			result = result.concat(listFiles(path.join(dir, entry.name), relativePath));
		else if (entry.isFile())
			result.push(relativePath);
	}
	return result;
}

// Resolve a URL path inside base, refusing anything that escapes it
function resolveInside(base, relativePath) {
	const file = path.resolve(base, '.' + path.sep + relativePath);
	return file === base || file.startsWith(base + path.sep) ? file : null;
}

http.createServer((request, response) => {
	// Cross-origin isolation, so threads (SharedArrayBuffer) can be used later
	response.setHeader('Cross-Origin-Opener-Policy', 'same-origin');
	response.setHeader('Cross-Origin-Embedder-Policy', 'require-corp');
	response.setHeader('Cache-Control', 'no-store');

	let urlPath;
	try {
		urlPath = decodeURIComponent(new URL(request.url, 'http://localhost').pathname);
	} catch {
		response.writeHead(400).end();
		return;
	}

	if (urlPath === '/game-files.json') {
		if (!gameDir) {
			response.writeHead(404).end('SURREAL_GAME_DIR is not set');
			return;
		}
		response.writeHead(200, { 'Content-Type': contentTypes['.json'] }).end(JSON.stringify(listFiles(gameDir, '')));
		return;
	}

	// Hidden files and folders (such as a .git folder in the game folder) are never served
	if (urlPath.split('/').some((part) => part.startsWith('.'))) {
		response.writeHead(404).end();
		return;
	}

	let file;
	if (urlPath.startsWith('/game/') && gameDir)
		file = resolveInside(gameDir, urlPath.substring('/game/'.length));
	else
		file = resolveInside(root, urlPath === '/' ? 'index.html' : urlPath.substring(1));

	if (!file || !fs.existsSync(file) || !fs.statSync(file).isFile()) {
		response.writeHead(404).end();
		return;
	}

	response.writeHead(200, { 'Content-Type': contentTypes[path.extname(file).toLowerCase()] || 'application/octet-stream' });
	fs.createReadStream(file).pipe(response);
}).listen(port, host, () => {
	console.log(`Serving ${root} on ${host}:${port}` + (gameDir ? ` with game files from ${gameDir}` : ''));
	if (host === '127.0.0.1' || host === 'localhost')
		return;
	// Print the addresses other computers can use
	const addresses = host === '0.0.0.0' ? Object.values(os.networkInterfaces()).flat().filter((a) => a.family === 'IPv4' && !a.internal).map((a) => a.address) : [host];
	for (const address of addresses)
		console.log(`  http://${address}:${port}/`);
});
