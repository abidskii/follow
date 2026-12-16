import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { requireRule, worker, type Command } from './worker.ts';

async function command(): Promise<Command> {
  const [name, id, flag, ticket, ...extra] = process.argv.slice(2);
  requireRule(extra.length === 0);
  if (name === 'discover' && !id) return { command: name, source: process.env.FOLLOW_SOURCE };
  requireRule(/^[1-9][0-9]{0,18}$/.test(id));
  if (name === 'journal' && !flag) return { command: name, id };
  if (name === 'resolve' && ['submitted', 'not_sent'].includes(flag) && ticket)
    return { command: name, id, decision: flag, ticket };
  requireRule(
    (name === 'prepare' && !flag) ||
      (name === 'draft' && flag === '--use-model' && !ticket) ||
      (name === 'submit' && flag === '--approve' && ticket),
  );
  let text = '';
  process.stdin.setEncoding('utf8');
  for await (const chunk of process.stdin) {
    text += chunk;
    requireRule(text.length <= 65536);
  }
  if (name === 'draft') return { command: name, id, facts: text };
  return { command: name, id, answers: JSON.parse(text), ticket };
}

async function main() {
  const cmd = await command();
  const dispatch = worker(cmd, process.env);
  const native = process.env.FOLLOW_AGENT_BIN;
  const child = native
    ? spawn(native, [], { stdio: ['pipe', 'pipe', 'ignore'] })
    : spawn('docker', ['compose', 'exec', '-T', 'app', 'follow_agent'], {
        stdio: ['pipe', 'pipe', 'ignore'],
      });
  const exit = new Promise<number | null>((resolve) => {
    child.on('error', () => resolve(null));
    child.on('close', resolve);
  });
  child.stdin.on('error', () => child.kill());
  const timer = setTimeout(() => child.kill(), 125000);
  try {
    const lines = createInterface({ input: child.stdout });
    child.stdin.write(JSON.stringify(cmd) + '\n');
    for await (const line of lines) {
      const msg = JSON.parse(line);
      if ('result' in msg) {
        requireRule((await exit) === 0);
        process.stdout.write(JSON.stringify(msg.result, null, 2) + '\n');
        return;
      }
      if ('error' in msg) {
        console.error(msg.error);
        process.exitCode = 1;
        return;
      }
      requireRule(typeof msg.tool === 'string');
      try {
        const output = await dispatch(msg.tool, msg.input);
        child.stdin.write(JSON.stringify({ output }) + '\n');
      } catch {
        child.stdin.end('{}\n');
      }
    }
    throw new Error();
  } finally {
    clearTimeout(timer);
    child.stdin.destroy();
    if (child.exitCode === null) child.kill();
  }
}

main().catch(() => {
  console.error(
    'Agent unavailable or invalid command. Check configuration and journal before retrying.',
  );
  process.exitCode = 1;
});
