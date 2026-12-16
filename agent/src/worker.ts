import { chromium } from 'playwright';
import robotsParser from 'robots-parser';
import { createHash } from 'node:crypto';
import { setTimeout as sleep } from 'node:timers/promises';

const agent = 'FollowAgent';
type Answers = { name: string; email: string; coverLetter: string };
export type Command = {
  command: 'discover' | 'prepare' | 'submit' | 'resolve' | 'journal' | 'draft';
  id?: string;
  ticket?: string;
  decision?: string;
  source?: string;
  answers?: Answers;
  facts?: string;
};

export function requireRule(value: unknown): asserts value {
  if (!value) throw new Error('Policy or input check failed');
}

function url(value: string) {
  const parsed = new URL(value);
  requireRule(
    parsed.href === value &&
      !parsed.username &&
      !parsed.password &&
      !value.includes('#') &&
      !value.includes('?') &&
      !parsed.pathname.includes('%') &&
      (parsed.protocol === 'https:' || (parsed.protocol === 'http:' && parsed.hostname === '127.0.0.1')),
  );
  return parsed;
}

async function request(address: string, mime: string, options: RequestInit = {}) {
  const response = await fetch(address, {
    ...options,
    redirect: 'error',
    signal: AbortSignal.timeout(10000),
    headers: { 'User-Agent': agent, ...options.headers },
  });
  try {
    requireRule(
      response.status === 200 &&
        response.body &&
        response.headers.get('content-type')?.split(';')[0].trim() === mime &&
        !response.headers.has('retry-after') &&
        !response.headers.has('x-robots-tag'),
    );
    const reader = response.body.getReader();
    const parts: Uint8Array[] = [];
    let size = 0;
    try {
      for (;;) {
        const { done, value } = await reader.read();
        if (done) break;
        size += value.byteLength;
        requireRule(size <= 1024 * 1024);
        parts.push(value);
      }
    } finally {
      reader.releaseLock();
    }
    return new TextDecoder('utf-8', { fatal: true }).decode(Buffer.concat(parts));
  } finally {
    await response.body?.cancel().catch(() => {});
  }
}

// Fetch only operator-approved URLs, then use an offline, scriptless browser.
// No page script, resource, form, cookie or redirect can initiate a network action.
async function inspect(html: string, command: Command) {
  const browser = await chromium.launch({
    timeout: 15000,
    env: {
      HOME: process.env.HOME ?? '',
      PATH: process.env.PATH ?? '',
      LANG: 'C.UTF-8',
    },
  });
  try {
    const page = await browser.newPage({
      javaScriptEnabled: false,
      offline: true,
      serviceWorkers: 'block',
      acceptDownloads: false,
    });
    page.setDefaultTimeout(5000);
    await page.route('**/*', (route) => route.abort());
    await page.setContent(html, { waitUntil: 'domcontentloaded' });
    requireRule(
      !(await page
        .locator(
          '[src*="captcha" i],base,iframe,object,embed,meta[http-equiv],meta[name="robots" i],meta[name="FollowAgent" i],input[type=password],[id*="captcha" i],[class*="captcha" i]',
        )
        .count()),
    );
    requireRule(
      !/captcha|verify you are human|access denied|automated (access|applications) (is |are )?(prohibited|forbidden)/i.test(
        await page.locator('body').innerText(),
      ),
    );
    if (command.command === 'discover') {
      const entries = await page.locator('script[type="application/ld+json"]').allTextContents();
      const jobs = [];
      for (const entry of entries) {
        const data = JSON.parse(entry);
        for (const item of [data['@graph'] ?? data].flat()) {
          if (item?.['@type'] !== 'JobPosting') continue;
          requireRule(
            typeof item.title === 'string' &&
              typeof item.hiringOrganization?.name === 'string' &&
              typeof item.url === 'string' &&
              jobs.length < 20,
          );
          jobs.push({
            companyName: item.hiringOrganization.name,
            jobTitle: item.title,
            jobUrl: item.url,
            ...(typeof item.description === 'string' && item.description.trim()
              ? { description: item.description }
              : {}),
          });
        }
      }
      return { jobs };
    }

    // Only handle self-contained forms with no client-side submission rules.
    requireRule(
      !(await page
        .locator(
          'script:not([type="application/ld+json"]),[onsubmit],[onclick],[oninput],[onchange],[formnovalidate],[novalidate]',
        )
        .count()),
    );
    const form = page.locator('form');
    requireRule(
      (await form.count()) === 1 && (await form.getAttribute('method'))?.toLowerCase() === 'post',
    );
    const action = await form.getAttribute('action');
    const encoding = await form.getAttribute('enctype');
    requireRule(action && (!encoding || encoding === 'application/x-www-form-urlencoded'));
    requireRule(
      !(await page
        .locator('[form],[formaction],[formmethod],[formenctype],select,[disabled],[readonly]')
        .count()),
    );
    requireRule(
      (await form.locator('input,textarea').count()) === 3 &&
        (await form.locator('button:not([name])[type=submit]').count()) === 1 &&
        (await form.locator('button').count()) === 1,
    );
    const answers = command.answers!;
    for (const key of ['name', 'email', 'coverLetter'] as const) {
      const field = form.locator(`[name="${key}"]`);
      const expected = { name: 'text', email: 'email', coverLetter: 'textarea' }[key];
      requireRule((await field.evaluate((el) => (el as HTMLInputElement).type)) === expected);
      requireRule(await field.isVisible());
      await field.fill(answers[key]);
      requireRule((await field.inputValue()) === answers[key]);
    }
    requireRule(
      (await form.evaluate((el) => (el as HTMLFormElement).checkValidity())) &&
        (await form.locator('button').isVisible()),
    );
    return { action };
  } finally {
    await browser.close();
  }
}

export function worker(cmd: Command, env: NodeJS.ProcessEnv) {
  let inspected: { jobUrl: string; destination: string; pageHash: string } | undefined;
  let sent = false;
  let readyAt = 0;
  return async (tool: string, input: unknown) => {
    requireRule(env.FOLLOW_READ_ALLOWED === 'yes');
    const source = url(env.FOLLOW_SOURCE ?? '');
    const prefix = url(env.FOLLOW_JOB_PREFIX ?? '');
    requireRule(prefix.origin === source.origin && prefix.pathname.endsWith('/'));
    const checkJob = (job: string) => {
      requireRule(url(job).href.startsWith(prefix.href) && job !== prefix.href);
    };

    if (tool === 'submit') {
      const review = input as Record<string, unknown>;
      requireRule(
        !sent &&
          inspected &&
          cmd.command === 'submit' &&
          env.FOLLOW_SUBMIT_ALLOWED === 'yes' &&
          cmd.ticket &&
          cmd.ticket === review.ticket &&
          cmd.id === review.id &&
          inspected.jobUrl === review.jobUrl &&
          inspected.pageHash === review.pageHash &&
          inspected.destination === review.destination &&
          inspected.destination === env.FOLLOW_SUBMIT_URL,
      );
      const answers = review.answers as Answers;
      for (const key of ['name', 'email', 'coverLetter'] as const)
        requireRule(answers[key] === cmd.answers?.[key]);
      sent = true;
      await sleep(Math.max(0, readyAt - Date.now()));
      const receipt = JSON.parse(
        await request(inspected.destination, 'application/json', {
          method: 'POST',
          headers: { 'Idempotency-Key': cmd.ticket },
          body: new URLSearchParams(cmd.answers),
        }),
      );
      requireRule(receipt.accepted === true && receipt.ticket === cmd.ticket);
      return { accepted: true, ticket: cmd.ticket };
    }

    requireRule(typeof input === 'string');
    if (tool === 'discover') requireRule(cmd.command === 'discover' && input === source.href);
    else {
      requireRule(tool === 'inspect' && (cmd.command === 'prepare' || cmd.command === 'submit'));
      checkJob(input);
      if (cmd.command === 'submit') requireRule(env.FOLLOW_SUBMIT_ALLOWED === 'yes');
    }
    const robotsUrl = source.origin + '/robots.txt';
    const rules = await request(robotsUrl, 'text/plain');
    requireRule(/^\s*user-agent\s*:/im.test(rules));
    const robots = robotsParser(robotsUrl, rules);
    const delay = Math.max(1, robots.getCrawlDelay(agent) ?? 0);
    requireRule(robots.isAllowed(input, agent) === true && delay <= 15);
    await sleep(delay * 1000);
    const html = await request(input, 'text/html');
    readyAt = Date.now() + delay * 1000;
    const result = await inspect(html, cmd);
    if (result.jobs) {
      for (const job of result.jobs) {
        checkJob(job.jobUrl);
        requireRule(robots.isAllowed(job.jobUrl, agent) === true);
      }
      return result.jobs;
    }
    const destination = url(new URL(result.action!, input).href);
    requireRule(
      destination.origin === source.origin && robots.isAllowed(destination.href, agent) === true,
    );
    if (cmd.command === 'submit') requireRule(env.FOLLOW_SUBMIT_URL === destination.href);
    inspected = {
      jobUrl: input,
      destination: destination.href,
      pageHash: createHash('sha256').update(html).digest('hex'),
    };
    return inspected;
  };
}
