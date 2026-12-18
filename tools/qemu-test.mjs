#!/usr/bin/env node
/** Headless QEMU acceptance for the user-mode kernel. Boot image; wait for isa-debug-exit 33. */
import { spawn } from 'node:child_process';
import { promises as fsp } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

export function runBoot({ image, timeoutMs = 30000 } = {}) {
  return new Promise((resolve, reject) => {
    const exe = process.env.QEMU || 'qemu-system-i386';
    const args = ['-machine','pc','-m','64','-drive','file=' + path.resolve(image).replace(/\\/g,'/') + ',format=raw,if=floppy','-boot','a','-display','none','-monitor','none','-serial','stdio','-parallel','none','-no-reboot','-rtc','base=utc','-device','isa-debug-exit,iobase=0xf4,iosize=0x04'];
    const child = spawn(exe, args, { stdio: ['ignore','pipe','pipe'], windowsHide: true });
    let stdout='', stderr='', timedOut=false;
    const tim = setTimeout(() => { timedOut=true; try { child.kill(); } catch {} }, timeoutMs);
    child.stdout.on('data', (d) => { stdout += d.toString(); });
    child.stderr.on('data', (d) => { stderr += d.toString(); });
    child.on('error', (e) => { clearTimeout(tim); reject(e); });
    child.on('close', (code, signal) => { clearTimeout(tim); resolve({ code, signal, stdout, stderr, timedOut }); });
  });
}

const isMain = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (isMain) {
  const image = process.argv[2] || 'dist/noctis-metal.img';
  const r = await runBoot({ image, timeoutMs: 25000 });
  await fsp.writeFile(path.resolve('dist/qemu-serial.log'), r.stdout.replace(/\r/g, ''), 'utf8');
  console.log(r.stdout);
  if (r.stderr) console.error('QEMU stderr: ' + r.stderr.slice(-1500));
  console.log('QEMU exit=' + r.code + ' timedOut=' + r.timedOut);
  const must = ['NOCTIS BARE METAL / 0.2.0', 'first int 0x80 syscall from ring3: nr=8 (CS=0x1b)', 'root: hello from ring3, pid=1 ppid=0', 'root: spawned child pids 2 and 3', 'root: spawned bad child 4', 'alpha: pid=2 ppid=1', 'alpha: sum=15', 'beta: pid=3 ppid=1', 'beta: yielding now', 'bad: pid=4 in ring3, trying to read kernel address 65536', 'user fault: killed pid 4 at eip=0x4000', 'root: back after yield', 'root: child 2 exit=11', 'beta: resumed and exiting', 'root: child 3 exit=22', 'root: child 4 exit=139', 'root: all children reaped; goodbye', 'all user processes exited; system halted. last exit code: 7'];
  const missing = must.filter((s) => !r.stdout.includes(s));
  if (missing.length) console.error('missing expected output: ' + missing.join(' | '));
  process.exitCode = r.code === 33 && !r.timedOut && missing.length === 0 ? 0 : 1;
}
