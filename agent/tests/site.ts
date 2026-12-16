import { createServer } from 'node:http';
import { once } from 'node:events';

export async function site() {
  const state = {
    robots: 'User-agent: *\nAllow: /',
    html: '<form method="post" action="/apply/1"><input name="name"><input type="email" name="email"><textarea name="coverLetter"></textarea><button type="submit">Apply</button></form>',
    posts: [] as { body: string; ticket: string }[],
    reads: [] as string[],
  };
  const server = createServer(async (req, res) => {
    if (req.method === 'POST' && req.url === '/apply/1') {
      let body = '';
      for await (const chunk of req) body += chunk;
      const ticket = String(req.headers['idempotency-key']);
      state.posts.push({ body, ticket });
      res.writeHead(200, { 'Content-Type': 'application/json' });
      res.end(JSON.stringify({ accepted: true, ticket }));
      return;
    }
    state.reads.push(req.url!);
    if (req.url === '/robots.txt') {
      res.writeHead(200, { 'Content-Type': 'text/plain' });
      res.end(state.robots);
    } else if (req.url === '/list') {
      const job = {
        '@type': 'JobPosting',
        title: 'Test engineer',
        hiringOrganization: { name: 'Fixture' },
        url: origin + '/jobs/1',
      };
      res.writeHead(200, { 'Content-Type': 'text/html' });
      res.end('<script type="application/ld+json">' + JSON.stringify(job) + '</script>');
    } else if (req.url === '/jobs/1') {
      res.writeHead(200, { 'Content-Type': 'text/html' });
      res.end(state.html);
    } else res.writeHead(302, { Location: '/unexpected' }).end();
  });
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  const address = server.address();
  if (!address || typeof address === 'string') throw new Error('Missing test address');
  const origin = 'http://127.0.0.1:' + address.port;
  const policy = {
    FOLLOW_READ_ALLOWED: 'yes',
    FOLLOW_SOURCE: origin + '/list',
    FOLLOW_JOB_PREFIX: origin + '/jobs/',
    FOLLOW_SUBMIT_ALLOWED: 'yes',
    FOLLOW_SUBMIT_URL: origin + '/apply/1',
  };
  return {
    origin,
    policy,
    state,
    close: () => {
      server.close();
      server.closeAllConnections();
    },
  };
}

export const answers = {
  name: 'Fixture',
  email: 'fixture@example.invalid',
  coverLetter: 'Synthetic example',
};
