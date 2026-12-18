// NOCTIS root JS program. The kernel starts this file in ring 3 as PID 1.
// Every child restarts the same file at its top, with os.args() giving its role.

let who = os.args();

if (who === '') {
  print('root: hello from ring3, pid=' + os.getpid() + ' ppid=' + os.getppid());
  let a = os.spawn('worker:alpha');
  let b = os.spawn('worker:beta');
  print('root: spawned child pids ' + a + ' and ' + b);
  let bad = os.spawn('worker:bad');
  print('root: spawned bad child ' + bad);
  os.yield();
  print('root: back after yield');
  let ra = os.wait(a);
  print('root: child ' + a + ' exit=' + ra);
  let rb = os.wait(b);
  print('root: child ' + b + ' exit=' + rb);
  let rbad = os.wait(bad);
  print('root: child ' + bad + ' exit=' + rbad);
  print('root: all children reaped; goodbye');
  os.exit(7);
} else if (who === 'worker:bad') {
  print('bad: pid=' + os.getpid() + ' in ring3, trying to read kernel address 65536');
  let x = os.peek(65536);
  print('bad: UNEXPECTED kernel memory read=' + x);
  os.exit(1);
} else if (who === 'worker:alpha') {
  print('alpha: pid=' + os.getpid() + ' ppid=' + os.getppid());
  let total = 0;
  let i = 1;
  while (i <= 5) { total = total + i; i = i + 1; }
  print('alpha: sum=' + total);
  os.exit(11);
} else if (who === 'worker:beta') {
  print('beta: pid=' + os.getpid() + ' ppid=' + os.getppid());
  print('beta: yielding now');
  os.yield();
  print('beta: resumed and exiting');
  os.exit(22);
} else {
  print('unknown role: ' + who);
  os.exit(99);
}
