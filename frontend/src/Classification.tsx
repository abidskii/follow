import { Button } from '@/components/ui/button';
import { Input } from '@/components/ui/input';
import { FilteredEmails } from './FilteredEmails';
import { JobButton } from './JobButton';
import { useEffect, useState } from 'react';
import { api, applications, message, type Page } from './api';

interface Review { mailbox: string; id: string; subject: string; sender: string; snippet: string; kind: string; company: string; title: string }

function ReviewForm({ row, saved }: { row: Review; saved: () => void }) {
  const [query, setQuery] = useState([row.company, row.title].filter(Boolean)[0] ?? '');
  const [items, setItems] = useState<Page['items']>([]);
  const [selected, select] = useState('');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  useEffect(() => {
    const controller = new AbortController();
    select(''); setItems([]);
    api<Page>(applications + '?' + new URLSearchParams({ q: query, pageSize: '100' }), { signal: controller.signal })
      .then(page => { if (!controller.signal.aborted) setItems(page.items); })
      .catch(e => { if (!controller.signal.aborted) setError(message(e)); });
    return () => controller.abort();
  }, [query]);
  async function resolve(applicationId: string) {
    setBusy(true); setError('');
    try {
      await api('/gmail/review', {method:'POST', body:JSON.stringify({mailbox:row.mailbox, message:row.id, applicationId})});
      saved();
    } catch(e) { setError(message(e)); } finally { setBusy(false); }
  }
  return <li className="gmail-message"><strong>{row.subject || 'No subject'}</strong>
    <small>{row.sender}</small><p>{row.snippet}</p>
    <p>{[row.kind, row.company, row.title].filter(Boolean).join(' · ')}</p>
    <label>Find application <Input value={query} onChange={e=>setQuery(e.target.value)}/></label>
    <select aria-label="Application to link" value={selected} onChange={e=>select(e.target.value)}>
      <option value="">Select application</option>{items.map(item=><option key={item.id} value={item.id}>{item.companyName} · {item.jobTitle} (#{item.id})</option>)}</select>
    <div className="gmail-actions"><Button disabled={busy || !selected} onClick={()=>resolve(selected)}>Link application</Button>
    <Button variant="outline" disabled={busy} onClick={()=>resolve('')}>Dismiss</Button></div>{error && <p role="alert">{error}</p>}</li>;
}

export function Classification() {
  const [rows, setRows] = useState<Review[]>();
  const [revision, refresh] = useState(0);
  const [error, setError] = useState('');
  const reload = () => refresh(n => n + 1);
  useEffect(() => {
    const abort = new AbortController();
    setError('');
    api<Review[]>('/gmail/reviews', { signal: abort.signal })
      .then(setRows)
      .catch(e => { if (!abort.signal.aborted) setError(message(e)); });
    return () => abort.abort();
  }, [revision]);
  return <div>
    <section className="panel">
      <h2>Email classification</h2>
      <p>Your AI settings control which Inbox emails pass the local filter. The model receives their sender, subject and preview. Provider charges may apply.</p>
      <JobButton kind="classify" onComplete={reload}/>
    </section>
    <FilteredEmails revision={revision}/>
    <section className="panel">
      <h2>Needs review</h2>
      {error ? <p role="alert">{error} <Button variant="outline" onClick={reload}>Retry</Button></p>
        : !rows ? <p role="status">Loading matches…</p>
        : !rows.length ? <p>No matches waiting for review.</p>
        : <ul>{rows.map(row => <ReviewForm key={row.mailbox + ':' + row.id} row={row} saved={reload}/>)}</ul>}
    </section>
  </div>;
}
