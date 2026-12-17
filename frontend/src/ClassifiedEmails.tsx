import { useContext, useEffect, useRef, useState } from 'react';
import { Badge } from '@/components/ui/badge';
import { Button } from '@/components/ui/button';
import { api, date, label, message, type Status } from './api';
import { Jobs, active } from './JobButton';

const categories = {
  application: 'Application', interview: 'Interview', assessment: 'Assessment',
  rejection: 'Rejection', offer: 'Offer', other_job: 'Other job update',
  linked: 'Application update',
};
const decisions = { review: 'Needs review', ignored: 'Dismissed', matched: 'Linked' };
interface Classified {
  id: string;
  status: Status | null;
  receivedAt: string;
  kind: keyof typeof categories;
  decision: keyof typeof decisions;
  company: string;
  title: string;
}
interface Results { items: Classified[]; more: boolean }

export function ClassifiedEmails({ revision, page, returnToTable }: { revision: number; page: number; returnToTable: boolean }) {
  const { classify, sync } = useContext(Jobs)!;
  const section = useRef<HTMLElement>(null);
  useEffect(() => {
    if (returnToTable) section.current?.scrollIntoView();
  }, [returnToTable, page]);
  const [results, setResults] = useState<Results>();
  const [error, setError] = useState('');
  const [retry, setRetry] = useState(0);
  const completed = !active(classify) ? classify?.id : undefined;
  const progress = (classify?.processed ?? 0) - (classify?.skipped ?? 0);

  useEffect(() => {
    const controller = new AbortController();
    const query = new URLSearchParams({ page: String(page) });
    api<Results>('/gmail/classified?' + query, { signal: controller.signal })
      .then(data => {
        if (controller.signal.aborted) return;
        setError('');
        if (page > 1 && !data.items.length) location.replace('#gmail/1');
        else setResults(data);
      })
      .catch(e => { if (!controller.signal.aborted) setError(message(e)); });
    return () => controller.abort();
  }, [page, progress, completed, sync?.processed, revision, retry]);

  function navigate(next: number) {
    setError('');
    setResults(undefined);
    location.hash = '#gmail/' + next;
  }

  return <section ref={section} className="panel" aria-labelledby="classified-heading">
    <h2 id="classified-heading">Classified emails</h2>
    {error && <p role="alert">{error} <Button variant="outline" onClick={() => setRetry(n => n + 1)}>Retry</Button></p>}
    {!error && !results && <p role="status">Loading classified emails…</p>}
    {results && (!results.items.length
      ? <p>No job-related emails classified yet.</p>
      : <>
        <table className="classified-table" aria-labelledby="classified-heading">
          <thead><tr>
            <th scope="col">Job title<span className="compact-detail"> / Company</span></th>
            <th scope="col" className="wide-detail">Company</th>
            <th scope="col">Email update<span className="compact-detail"> / Status</span></th>
            <th scope="col" className="wide-detail">Status</th>
            <th scope="col" className="wide-detail">Received</th>
          </tr></thead>
          <tbody>{results.items.map(mail => {
            const received = <time dateTime={mail.receivedAt}>{date(mail.receivedAt)}</time>;
            const status = mail.status
              ? <Badge className={'badge ' + mail.status}>{label(mail.status)}</Badge>
              : <Badge variant="outline">{decisions[mail.decision]}</Badge>;
            const href = '#gmail/' + page + '/' + encodeURIComponent(mail.id);
            return <tr key={mail.id} onClick={event => {
              if (!(event.target as Element).closest('a') && !window.getSelection()?.toString()) location.hash = href;
            }}>
              <td><a className="record-link" href={href}>{mail.title || 'View email'}</a>
                <div className="compact-detail">{mail.company || '—'}<small>{received}</small></div>
              </td>
              <td className="wide-detail">{mail.company || '—'}</td>
              <td><span>{categories[mail.kind]}</span><div className="compact-detail">{status}</div></td>
              <td className="wide-detail">{status}</td>
              <td className="wide-detail">{received}</td>
            </tr>;
          })}</tbody>
        </table>
        {(page > 1 || results.more) && <div className="gmail-actions mt-4 justify-between">
          <Button variant="outline" size="sm" disabled={page === 1} onClick={() => navigate(page - 1)}>Previous</Button>
          <span>Page {page}</span>
          <Button variant="outline" size="sm" disabled={!results.more} onClick={() => navigate(page + 1)}>Next</Button>
        </div>}
      </>)}
  </section>;
}
