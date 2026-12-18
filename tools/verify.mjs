#!/usr/bin/env node
/** NOCTIS Baremetal verification: host tests, build, image checks, real QEMU boot + REPL. */
import { spawnSync } from 'node:child_process';
import { promises as fsp } from 'node:fs';
import { createHash } from 'node:crypto';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { runRepl } from './qemu-test.mjs';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const results = [];
function rec(name, ok, detail) { results.push({ name, ok, detail: String(detail) }); console.log((ok ? '  [PASS] ' : '  [FAIL] ') + name + ' — ' + detail); }
function runSync(cmd, args, opts = {}) { return spawnSync(cmd, args, { cwd: ROOT, encoding: 'utf8', maxBuffer: 32 * 1024 * 1024, ...opts }); }

console.log('NOCTIS Baremetal verify');

// 1. Host unit tests of the freestanding JS runtime
try {
  const cc = runSync('gcc', ['-O0', '-g', '-Wall', '-Wextra', 'kernel/js.c', 'kernel/test_host.c', '-o', 'build/js_host.exe']);
  if (cc.status !== 0) throw new Error('host compile failed: ' + String(cc.stderr).slice(-500));
  const hr = runSync(path.join('build', 'js_host.exe'), []);
  const out = hr.stdout || '';
  const markers = ['14', 'loop 0', 'fib(10)= 55', 'hello world true true true -5', 'ReferenceError: variable is not defined', 'SyntaxError: unexpected token or input'];
  const missing = markers.filter((m) => !out.includes(m));
  if (hr.status !== 0 || missing.length) throw new Error('host test markers missing: ' + missing.join(', '));
  rec('host JS runtime tests', true, 'arithmetic, loop, recursion (fib 55), strings, errors — all expected outputs present');
} catch (e) { rec('host JS runtime tests', false, e.message); }

// 2. Build
let manifest = null;
try {
  const b = runSync(process.execPath, ['build.mjs']);
  if (b.status !== 0) throw new Error('build failed: ' + String(b.stderr || b.stdout).slice(-500));
  manifest = JSON.parse(await fsp.readFile(path.join(ROOT, 'dist', 'manifest.json'), 'utf8'));
  rec('build', true, 'boot.bin 512B; kernel.bin ' + manifest.kernelBytes + 'B; image ' + manifest.bytes + 'B');
} catch (e) { rec('build', false, e.message); }

// 3. Image structural checks
try {
  if (!manifest) throw new Error('no manifest');
  const img = await fsp.readFile(path.join(ROOT, 'dist', 'noctis-metal.img'));
  if (img.length !== 1474560) throw new Error('wrong image size ' + img.length);
  if (img[510] !== 0x55 || img[511] !== 0xaa) throw new Error('missing boot signature 0xAA55');
  if (manifest.kernelBytes > 65536) throw new Error('kernel exceeds 64KiB load window');
  const sha = createHash('sha256').update(img).digest('hex');
  if (sha !== manifest.sha256) throw new Error('manifest sha256 mismatch');
  rec('floppy image layout', true, '1,474,560 bytes; 0xAA55 at 510; kernel ' + manifest.kernelBytes + ' bytes at 0x10000; sha256 ' + sha.slice(0, 16) + '…');
} catch (e) { rec('floppy image layout', false, e.message); }

// 4. Real QEMU boot + serial REPL round trip
try {
  const lines = ["print('REPL>', 6 * 7);", "let x = 5; x = x + 1; print('x =', x);", "function sq(n) { return n * n; } print('sq(9) =', sq(9));", 'quit'];
  const r = await runRepl({ image: path.join(ROOT, 'dist', 'noctis-metal.img'), lines, timeoutMs: 25000 });
  await fsp.writeFile(path.join(ROOT, 'dist', 'qemu-serial.log'), r.stdout, 'utf8');
  const must = ['NOCTIS BARE METAL', 'sum(1..10) = 55', 'fib(10) = 55', 'javascript on bare metal: true NOCTIS Baremetal', 'REPL> 42', 'x = 6', 'sq(9) = 81', 'NOCTIS halted'];
  const missing = must.filter((m) => !r.stdout.includes(m));
  if (r.timedOut) throw new Error('QEMU timed out; last output: ' + r.stdout.slice(-300));
  if (r.code !== 33) throw new Error('QEMU exit ' + r.code + ' (expected 33 via isa-debug-exit), stderr: ' + String(r.stderr).slice(-300));
  if (missing.length) throw new Error('missing boot/REPL output: ' + missing.join(' | '));
  rec('QEMU boot + JS REPL', true, 'BIOS → 32-bit kernel; boot demo sum=55, fib=55; serial input produced REPL> 42, x=6, sq(9)=81; isa-debug-exit code 33');
} catch (e) { rec('QEMU boot + JS REPL', false, e.message); }

// 5. Lightweight public-safe scan (drive paths, private IPs, current username)
try {
  const skip = new Set(['.git', 'build', 'node_modules', '.tmp']);
  const exts = new Set(['.js', '.mjs', '.c', '.h', '.asm', '.md', '.json', '.txt', '.yml', '.yaml', '.img']);
  const files = [];
  async function walk(d) { for (const e of await fsp.readdir(d, { withFileTypes: true })) { if (e.isDirectory()) { if (!skip.has(e.name)) await walk(path.join(d, e.name)); } else if (exts.has(path.extname(e.name).toLowerCase()) && e.name !== 'noctis-metal.img') files.push(path.join(d, e.name)); } }
  await walk(ROOT);
  let user = ''; try { user = (await import('node:os')).userInfo().username; } catch {}
  const pats = [/(?:^|[^A-Za-z0-9])[A-Za-z]:[\\/][^\s"'<>|]+/g, /\b(?:10\.\d+\.\d+\.\d+|192\.168\.\d+\.\d+|172\.(?:1[6-9]|2\d|3[01])\.\d+\.\d+)\b/g];
  const hits = [];
  for (const f of files) { const text = await fsp.readFile(f, 'utf8'); for (const p of pats) { p.lastIndex = 0; if (p.test(text)) hits.push(path.relative(ROOT, f) + ' ' + p); } if (user.length >= 4 && text.toLowerCase().includes(user.toLowerCase())) hits.push(path.relative(ROOT, f) + ' username'); }
  if (hits.length) throw new Error('sensitive text: ' + hits.slice(0, 5).join(', '));
  rec('public-safe scan', true, files.length + ' text files; no drive paths/private IPs/current username');
} catch (e) { rec('public-safe scan', false, e.message); }

const failed = results.filter((r) => !r.ok).length;
console.log('\nSummary: ' + (results.length - failed) + ' passed, ' + failed + ' failed');
if (failed) process.exitCode = 1;
