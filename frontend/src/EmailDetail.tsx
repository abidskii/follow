import { useEffect, useState } from 'react';
import { Button } from '@/components/ui/button';
import { api, message } from './api';

interface Email {
  sender: string;
  subject: string;
  receivedAt: string;
  company: string;
  title: string;
  snippet: string;
  mimeType?: string;
  body?: string;
}

function readableBody(mail: Email) {
  if (!mail.body) return '';
  try {
    const bytes = Uint8Array.from(atob(mail.body.replace(/-/g, '+').replace(/_/g, '/')), c => c.charCodeAt(0));
    const text = new TextDecoder().decode(bytes);
    if (mail.mimeType === 'text/plain') return text.trim();
    if (mail.mimeType !== 'text/html') return '';
    // Template contents stay inert. Only return text, never mount email markup.
    const template = document.createElement('template');
    template.innerHTML = text;
    const content = template.content;
    content.querySelectorAll('script, style, title, noscript, svg, iframe, object, [hidden]').forEach(node => node.remove());
    content.querySelectorAll('br, p, div, li, tr, h1, h2, h3, blockquote').forEach(node => node.after('\n'));
    return content.textContent?.replace(/[ \t]+/g, ' ').replace(/\n\s*\n/g, '\n\n').trim() ?? '';
  } catch {
    return '';
  }
}

export function EmailDetail({ id, page }: { id: string; page: number }) {
  const [email, setEmail] = useState<Email>();
  const [error, setError] = useState('');
  const [retry, setRetry] = useState(0);
  useEffect(() => {
    const controller = new AbortController();
    setError('');
    setEmail(undefined);
    api<Email>('/gmail/email?id=' + encodeURIComponent(id), { signal: controller.signal })
      .then(mail => { if (!controller.signal.aborted) setEmail({ ...mail, body: readableBody(mail) }); })
      .catch(e => { if (!controller.signal.aborted) setError(message(e)); });
    return () => controller.abort();
  }, [id, retry]);

  return <main className="wrap gmail-page email-detail">
    <div className="hero">
      <a className="record-link" href={'#gmail/' + page}>← Back to classified emails</a>
      <Button asChild variant="outline" size="sm">
        <a href={'https://mail.google.com/mail/u/0/#all/' + encodeURIComponent(id)}
          target="_blank" rel="noopener noreferrer">Open in Gmail ↗</a>
      </Button>
    </div>
    {error ? <p role="alert">{error} <Button variant="outline" onClick={() => setRetry(n => n + 1)}>Retry</Button></p>
      : !email ? <p role="status">Loading email…</p>
      : <article className="panel">
        <small>{[email.title, email.company].filter(Boolean).join(' · ')}</small>
        <h1>{email.subject || 'No subject'}</h1>
        <div className="flex flex-wrap justify-between gap-2">
          <strong>{email.sender || 'Unknown sender'}</strong>
          <time dateTime={email.receivedAt}>{new Date(email.receivedAt).toLocaleString()}</time>
        </div>
        {!email.body && <p role="status">Full message unavailable. Showing the saved preview.</p>}
        <div className="email-body" dir="auto">{email.body || email.snippet || 'No preview available.'}</div>
      </article>}
  </main>;
}
