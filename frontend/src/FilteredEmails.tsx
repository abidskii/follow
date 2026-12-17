import { useContext, useEffect, useState } from 'react';
import { Button } from '@/components/ui/button';
import { Jobs, active } from './JobButton';
import { api, message } from './api';

interface Filtered {
  mailbox: string; id: string; subject: string; sender: string; snippet: string; reason: string;
}
interface Results { items: Filtered[]; more: boolean }

export function FilteredEmails({ revision }: { revision: number }) {
  const { classify, sync, enqueue } = useContext(Jobs)!;
  const [page, setPage] = useState(1);
  const [open, setOpen] = useState(false);
  const [results, setResults] = useState<Results>();
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);
  const [retry, setRetry] = useState(0);
  const syncing = active(sync);
  useEffect(() => {
    if (!open) return;
    const controller = new AbortController();
    setError('');
    setResults(undefined);
    api<Results>('/gmail/filtered?page=' + page, { signal: controller.signal })
      .then(data => {
        if (controller.signal.aborted) return;
        if (!data.items.length && page > 1) setPage(1);
        else setResults(data);
      })
      .catch(e => { if (!controller.signal.aborted) setError(message(e)); });
    return () => controller.abort();
  }, [page, open, revision, retry, syncing]);

  async function recover(row: Filtered) {
    setBusy(true);
    setError('');
    try { await enqueue('classify', false, { mailbox: row.mailbox, message: row.id }); }
    catch (e) { setError(message(e)); }
    finally { setBusy(false); }
  }

  return <details className="panel" onToggle={e => setOpen(e.currentTarget.open)}>
    <summary className="cursor-pointer font-semibold">Skipped emails</summary>
    <p>These messages were filtered locally. Send an individual sender, subject and preview to your model to check a missed opportunity.</p>
    {error && <p role="alert">{error} <Button variant="outline" onClick={() => setRetry(n => n + 1)}>Retry</Button></p>}
    {!results && !error && <p role="status">Loading skipped emails…</p>}
    {results && (!results.items.length ? <p>No skipped emails.</p> : <>
      <ul>{results.items.map(row => <li key={row.mailbox + ':' + row.id} className="gmail-message">
        <strong>{row.subject || 'No subject'}</strong>
        <small>{row.sender}</small><p>{row.snippet}</p>
        <div className="gmail-actions">
          <span>{row.reason}</span>
          <Button variant="outline" disabled={busy || active(classify)} onClick={() => recover(row)}>Send to AI</Button>
        </div>
      </li>)}</ul>
      {(page > 1 || results.more) && <footer>
        <Button variant="outline" disabled={page === 1} onClick={() => setPage(page - 1)}>Previous</Button>
        <span>Page {page}</span>
        <Button variant="outline" disabled={!results.more} onClick={() => setPage(page + 1)}>Next</Button>
      </footer>}
    </>)}
  </details>;
}
