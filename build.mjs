#!/usr/bin/env node
/** Build NOCTIS Baremetal 0.2.0 floppy image: kernel + ring-3 JS runtime + root JS program. */
import { spawnSync } from 'node:child_process';
import { promises as fsp, mkdirSync } from 'node:fs';
import { createHash } from 'node:crypto';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = path.dirname(fileURLToPath(import.meta.url));
const B = path.join(ROOT, 'build'), D = path.join(ROOT, 'dist');
mkdirSync(B, { recursive: true }); mkdirSync(D, { recursive: true });
function run(cmd, args) {
  process.stdout.write('> ' + cmd + ' ' + args.join(' ') + '\n');
  const r = spawnSync(cmd, args, { cwd: ROOT, stdio: 'inherit' });
  if (r.error) throw r.error;
  if (r.status !== 0) throw new Error(cmd + ' exited ' + r.status);
}
function cString(s) {
  let out='"';
  for (const ch of s) {
    const c = ch.codePointAt(0);
    if (ch==='\\') out+='\\\\'; else if (ch==='"') out+='\\"'; else if (ch==='\n') out+='\\n'; else if (ch==='\r') out+='\\r'; else if (ch==='\t') out+='\\t';
    else if (c < 32 || c > 126) out += '\\x' + c.toString(16).padStart(2,'0'); else out += ch;
  }
  return out + '"';
}

/* 1. boot sector */
run('nasm', ['-f', 'bin', 'boot/boot.asm', '-o', 'build/boot.bin']);

/* 2. root JS program -> C include */
const rootJs = await fsp.readFile(path.join(ROOT, 'programs', 'init.js'), 'utf8');
await fsp.writeFile(path.join(B, 'root_js.inc'), 'static const char root_js[] = ' + cString(rootJs) + ';\n');

/* 3. ring-3 JS runtime image at USER_BASE=0x40000000 */
const cflags = ['-m32','-Os','-ffreestanding','-fno-pic','-fno-pie','-fno-stack-protector','-fno-asynchronous-unwind-tables','-fno-unwind-tables','-fno-builtin','-nostdlib','-Wall','-Wextra'];
run('gcc', [...cflags, '-I', 'build', '-c', 'user/entry.c', '-o', 'build/user_entry.o']);
run('gcc', [...cflags, '-I', 'build', '-c', 'user/runtime.c', '-o', 'build/user_runtime.o']);
run('gcc', [...cflags, '-I', 'build', '-c', 'user/js.c', '-o', 'build/user_js.o']);
run('ld', ['-m', 'i386pe', '-Ttext', '0x40000000', '-e', '_start', '-o', 'build/user.exe', 'build/user_entry.o', 'build/user_runtime.o', 'build/user_js.o']);
run('objcopy', ['-O', 'binary', '--only-section=.text', '--only-section=.rdata', '--only-section=.data', 'build/user.exe', 'build/user.bin']);
const userBin = await fsp.readFile(path.join(B, 'user.bin'));
if (userBin.length === 0 || userBin.length > 0x300000) throw new Error('user.bin has unexpected size ' + userBin.length);
const blobLines = [];
for (let i = 0; i < userBin.length; i += 24) blobLines.push('  ' + Array.from(userBin.subarray(i, i + 24), (b) => '0x' + b.toString(16).padStart(2, '0')).join(',') + ',');
await fsp.writeFile(path.join(B, 'user_blob.inc'), '/* generated from build/user.bin; do not edit */\nstatic const unsigned char user_blob[] = {\n' + blobLines.join('\n') + '\n};\n#define USER_BLOB_SIZE ' + userBin.length + 'u\n');

/* 4. kernel + asm helpers */
run('nasm', ['-f', 'win32', 'kernel/asm.asm', '-o', 'build/asm.obj']);
run('gcc', [...cflags, '-c', 'kernel/start.c', '-o', 'build/start.o']);
run('gcc', [...cflags, '-I', 'build', '-c', 'kernel/kernel.c', '-o', 'build/kernel.o']);
run('ld', ['-m', 'i386pe', '-Ttext', '0x10000', '-e', '_start', '-o', 'build/kernel.exe', 'build/start.o', 'build/kernel.o', 'build/asm.obj']);
run('objcopy', ['-O', 'binary', '--only-section=.text', '--only-section=.rdata', '--only-section=.data', 'build/kernel.exe', 'build/kernel.bin']);
const boot = await fsp.readFile(path.join(B, 'boot.bin'));
const kernel = await fsp.readFile(path.join(B, 'kernel.bin'));
if (boot.length !== 512 || boot[510] !== 0x55 || boot[511] !== 0xaa) throw new Error('bad boot sector');
if (kernel.length > 65536) throw new Error('kernel.bin is ' + kernel.length + ' > 64 KiB boot limit');
const image = Buffer.alloc(1474560); boot.copy(image, 0); kernel.copy(image, 512);
await fsp.writeFile(path.join(D, 'noctis-metal.img'), image);
const sha = createHash('sha256').update(image).digest('hex');
const manifest = { name: 'NOCTIS Baremetal', version: '0.2.0', image: 'dist/noctis-metal.img', bytes: image.length, bootSectorBytes: 512, kernelBytes: kernel.length, userImageBytes: userBin.length, loadAddress: '0x10000', userBase: '0x40000000', protectedMode: 32, sha256: sha, features: ['ring3','paging-4mib-pse','int80-syscalls','cooperative-processes','os.spawn','os.wait','os.yield','os.exit'] };
await fsp.writeFile(path.join(D, 'manifest.json'), JSON.stringify(manifest, null, 2) + '\n');
console.log('built dist/noctis-metal.img  ' + image.length + ' bytes  kernel ' + kernel.length + 'B  user ' + userBin.length + 'B  sha256 ' + sha);
