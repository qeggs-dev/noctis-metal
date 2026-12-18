#!/usr/bin/env node
/** NOCTIS Baremetal 0.2.0 verification: host JS tests, build, image checks, real QEMU user-mode boot. */
import { spawnSync } from 'node:child_process';
import { promises as fsp } from 'node:fs';
import { createHash } from 'node:crypto';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { runBoot } from './qemu-test.mjs';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const results = [];
function rec(name, ok, detail) { results.push({ name, ok, detail: String(detail) }); console.log((ok ? '  [PASS] ' : '  [FAIL] ') + name + ' — ' + detail); }
function runSync(cmd, args, opts = {}) { return spawnSync(cmd, args, { cwd: ROOT, encoding: 'utf8', maxBuffer: 32 * 1024 * 1024, ...opts }); }

console.log('NOCTIS Baremetal 0.2.0 verify');

// 1. Host unit tests of the JS runtime (same user/js.c that runs in ring 3)
try {
  const cc = runSync('gcc', ['-O0', '-g', '-Wall', '-Wextra', 'user/js.c', 'kernel/test_host.c', '-o', 'build/js_host.exe']);
  if (cc.status !== 0) throw new Error('host compile failed: ' + String(cc.stderr).slice(-500));
  const hr = runSync(path.join('build', 'js_host.exe'), []);
  const out = hr.stdout || '';
  const markers = ['14', 'loop 0', 'fib(10)= 55', 'hello world true true true -5', 'ReferenceError: variable is not defined', 'SyntaxError: unexpected token or input', '42 1 unit-args', 'spawned 101', 'waited 11 peek 5', 'stub spawn_count=1 yield_count=1 exit_code=9'];
  const missing = markers.filter((m) => !out.includes(m));
  if (hr.status !== 0 || missing.length) throw new Error('host test markers missing: ' + missing.join(', '));
  rec('host JS runtime + os.* API tests', true, 'arithmetic, loop, recursion(fib 55), strings, errors, os.getpid/getppid/args/spawn/yield/wait/peek/exit (stubbed syscalls)');
} catch (e) { rec('host JS runtime + os.* API tests', false, e.message); }

// 2. Build
let manifest = null;
try {
  const b = runSync(process.execPath, ['build.mjs']);
  if (b.status !== 0) throw new Error('build failed: ' + String(b.stderr || b.stdout).slice(-500));
  manifest = JSON.parse(await fsp.readFile(path.join(ROOT, 'dist', 'manifest.json'), 'utf8'));
  rec('build', true, 'kernel.bin ' + manifest.kernelBytes + 'B; user.bin ' + manifest.userImageBytes + 'B @ ' + manifest.userBase + '; image ' + manifest.bytes + 'B');
} catch (e) { rec('build', false, e.message); }

// 3. Image structural checks
try {
  if (!manifest) throw new Error('no manifest');
  const img = await fsp.readFile(path.join(ROOT, 'dist', 'noctis-metal.img'));
  if (img.length !== 1474560) throw new Error('wrong image size ' + img.length);
  if (img[510] !== 0x55 || img[511] !== 0xaa) throw new Error('missing boot signature 0xAA55');
  if (manifest.kernelBytes > 65536) throw new Error('kernel exceeds 64KiB load window');
  if (manifest.userImageBytes < 4096 || manifest.userImageBytes > 0x300000) throw new Error('bad user image size');
  if (manifest.userBase !== '0x40000000' || manifest.version !== '0.2.0') throw new Error('unexpected manifest fields');
  const sha = createHash('sha256').update(img).digest('hex');
  if (sha !== manifest.sha256) throw new Error('manifest sha256 mismatch');
  rec('floppy image layout', true, '1,474,560 bytes; 0xAA55; kernel ' + manifest.kernelBytes + 'B at 0x10000; ring3 image ' + manifest.userImageBytes + 'B at 0x40000000; sha256 ' + sha.slice(0, 16) + '…');
} catch (e) { rec('floppy image layout', false, e.message); }

// 4. Real QEMU boot: root JS in ring 3 spawns children, waits, yields; bad child faults but system survives
try {
  const r = await runBoot({ image: path.join(ROOT, 'dist', 'noctis-metal.img'), timeoutMs: 30000 });
  await fsp.writeFile(path.join(ROOT, 'dist', 'qemu-serial.log'), r.stdout.replace(/\r/g, ''), 'utf8');
  const must = ['NOCTIS BARE METAL / 0.2.0', 'GDT/TSS ready: user code 0x1B, user data 0x23', 'paging enabled (4MiB PSE, kernel supervisor-only)', 'first int 0x80 syscall from ring3: nr=8 (CS=0x1b)', 'root: hello from ring3, pid=1 ppid=0', 'root: spawned child pids 2 and 3', 'root: spawned bad child 4', 'alpha: pid=2 ppid=1', 'alpha: sum=15', 'beta: pid=3 ppid=1', 'beta: yielding now', 'bad: pid=4 in ring3, trying to read kernel address 65536', 'user fault: killed pid 4 at eip=0x4000', 'root: back after yield', 'root: child 2 exit=11', 'beta: resumed and exiting', 'root: child 3 exit=22', 'root: child 4 exit=139', 'root: all children reaped; goodbye', 'all user processes exited; system halted. last exit code: 7'];
  const missing = must.filter((m) => !r.stdout.includes(m));
  if (r.timedOut) throw new Error('QEMU timed out; last output: ' + r.stdout.slice(-300));
  if (r.code !== 33) throw new Error('QEMU exit ' + r.code + ' (expected 33 via isa-debug-exit), stderr: ' + String(r.stderr).slice(-300));
  if (missing.length) throw new Error('missing user-mode output: ' + missing.join(' | '));
  // ordering proof: root → children → fault isolated → root resumes; child exit codes picked by wait come from child exit()
  const ordered = ['root: hello from ring3', 'alpha: pid=2', 'beta: pid=3', 'bad: pid=4 in ring3', 'user fault: killed pid 4', 'root: back after yield', 'root: child 2 exit=11', 'beta: resumed and exiting', 'root: child 3 exit=22', 'root: child 4 exit=139', 'root: all children reaped', 'all user processes exited'];
  let prev = -1; for (const s of ordered) { const at = r.stdout.indexOf(s); if (at <= prev) throw new Error('output order mismatch at: ' + s); prev = at; }
  rec('QEMU ring3 boot + process API', true, 'BIOS → GDT/TSS → PSE paging → ring3 init.js(pid1) → spawn 2,3,4 → yield/wait/exit (11,22,139) → fault in pid4 isolated → system exit 33, last exit 7');
} catch (e) { rec('QEMU ring3 boot + process API', false, e.message); }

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
