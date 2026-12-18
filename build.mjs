#!/usr/bin/env node
/** Build NOCTIS bare-metal floppy image. Needs nasm, MinGW-w64 32-bit gcc, ld, objcopy. */
import { spawnSync } from 'node:child_process';
import { promises as fsp, mkdirSync, existsSync } from 'node:fs';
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
run('nasm', ['-f', 'bin', 'boot/boot.asm', '-o', 'build/boot.bin']);
run('nasm', ['-f', 'bin', 'boot/boot.asm', '-o', 'build/boot.bin']);
const cflags = ['-m32','-Os','-ffreestanding','-fno-pic','-fno-stack-protector','-fno-asynchronous-unwind-tables','-fno-unwind-tables','-fno-builtin','-nostdlib','-Wall','-Wextra'];
run('gcc', [...cflags, '-c', 'kernel/start.c', '-o', 'build/start.o']);
run('gcc', [...cflags, '-c', 'kernel/js.c', '-o', 'build/js.o']);
run('gcc', [...cflags, '-c', 'kernel/kernel.c', '-o', 'build/kernel.o']);
run('ld', ['-m', 'i386pe', '-Ttext', '0x10000', '-e', '_start', '-o', 'build/kernel.exe', 'build/start.o', 'build/js.o', 'build/kernel.o']);
run('objcopy', ['-O', 'binary', '--only-section=.text', '--only-section=.rdata', 'build/kernel.exe', 'build/kernel.bin']);
const boot = await fsp.readFile(path.join(B, 'boot.bin'));
const kernel = await fsp.readFile(path.join(B, 'kernel.bin'));
if (boot.length !== 512 || boot[510] !== 0x55 || boot[511] !== 0xaa) throw new Error('bad boot sector');
if (kernel.length > 65536) throw new Error('kernel.bin is ' + kernel.length + ' > 64 KiB boot limit');
const image = Buffer.alloc(1474560); boot.copy(image, 0); kernel.copy(image, 512);
await fsp.writeFile(path.join(D, 'noctis-metal.img'), image);
const sha = (await import('node:crypto')).createHash('sha256').update(image).digest('hex');
const manifest = { name: 'NOCTIS Baremetal', version: '0.1.0', image: 'dist/noctis-metal.img', bytes: image.length, bootSectorBytes: 512, kernelBytes: kernel.length, loadAddress: '0x10000', protectedMode: 32, sha256: sha, symbols: { jsRuntime: 'kernel/js.c', entry: 'kernel/start.c', boot: 'boot/boot.asm' } };
await fsp.writeFile(path.join(D, 'manifest.json'), JSON.stringify(manifest, null, 2) + '\n');
console.log('built dist/noctis-metal.img  ' + image.length + ' bytes  kernel ' + kernel.length + ' bytes  sha256 ' + sha);
