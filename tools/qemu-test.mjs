#!/usr/bin/env node
/** Headless QEMU acceptance: boot the floppy image, feed the serial REPL, expect debug-exit 33. */
import { spawn } from 'node:child_process';
import { promises as fsp } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
export function runQemu({ image, input, timeoutMs = 20000 } = {}) {
  return new Promise((resolve, reject) => {
    const exe = process.env.QEMU || 'qemu-system-i386';
    const args = ['-machine','pc','-m','32','-drive','file=' + path.resolve(image).replace(/\\/g,'/') + ',format=raw,if=floppy','-boot','a','-display','none','-monitor','none','-serial','stdio','-parallel','none','-no-reboot','-rtc','base=utc','-device','isa-debug-exit,iobase=0xf4,iosize=0x04'];
    const child = spawn(exe, args, { stdio: ['pipe','pipe','pipe'], windowsHide: true });
    let stdout='', stderr='', timedOut=false, sent=false;
    const send = () => { if (sent) return; sent=true; try { child.stdin.write(input || ''); child.stdin.end(); } catch {} };
    const fallback = setTimeout(() => { if (!sent) send(); }, 1500);
    const tim = setTimeout(() => { timedOut=true; try { child.kill(); } catch {} }, timeoutMs);
    child.stdout.on('data', (d) => { stdout += d.toString(); if (!sent && stdout.includes('njs> ')) setTimeout(send, 50); });
    child.stderr.on('data', (d) => { stderr += d.toString(); });
    child.on('error', (e) => { clearTimeout(tim); clearTimeout(fallback); reject(e); });
    child.on('close', (code, signal) => { clearTimeout(tim); clearTimeout(fallback); resolve({ code, signal, stdout, stderr, timedOut }); });
  });
}
const isMain = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
export function runRepl({ image, lines, timeoutMs = 20000 }) {
  return new Promise((resolve, reject) => {
    const exe = process.env.QEMU || 'qemu-system-i386';
    const args = ['-machine','pc','-m','32','-drive','file=' + path.resolve(image).replace(/\\/g,'/') + ',format=raw,if=floppy','-boot','a','-display','none','-monitor','none','-serial','stdio','-parallel','none','-no-reboot','-rtc','base=utc','-device','isa-debug-exit,iobase=0xf4,iosize=0x04'];
    const child = spawn(exe, args, { stdio: ['pipe','pipe','pipe'], windowsHide: true });
    let stdout='', stderr='', sent=0, timedOut=false;
    const tim = setTimeout(() => { timedOut=true; try { child.kill(); } catch {} }, timeoutMs);
    child.stdout.on('data', (d) => {
      stdout += d.toString();
      let prompts = 0; let at = 0;
      while ((at = stdout.indexOf('njs> ', at)) >= 0) { prompts++; at += 5; }
      while (sent < lines.length && prompts > sent) {
        const line = lines[sent++];
        try { child.stdin.write(line + '\n'); } catch {}
      }
    });
    child.stderr.on('data', (d) => { stderr += d.toString(); });
    child.on('error', (e) => { clearTimeout(tim); reject(e); });
    child.on('close', (code, signal) => { clearTimeout(tim); resolve({ code, signal, stdout, stderr, timedOut }); });
  });
}
if (isMain) {
  const image = process.argv[2] || 'dist/noctis-metal.img';
  const lines = ["print('REPL>', 6 * 7);", "let x = 5; x = x + 1; print('x =', x);", "function sq(n) { return n * n; } print('sq(9) =', sq(9));", 'quit'];
  const r = await runRepl({ image, lines, timeoutMs: 20000 });
  await fsp.writeFile(path.resolve('dist/qemu-serial.log'), r.stdout, 'utf8');
  console.log(r.stdout);
  if (r.stderr) console.error('QEMU stderr: ' + r.stderr.slice(-1500));
  console.log('QEMU exit=' + r.code + ' timedOut=' + r.timedOut);
  process.exitCode = r.code === 33 && r.stdout.includes('fib(10) = 55') && r.stdout.includes('REPL> 42') && r.stdout.includes('x = 6') && r.stdout.includes('sq(9) = 81') ? 0 : 1;
}
