import { Button } from '@/components/ui/button';
import { createContext, useContext, useEffect, useState } from 'react';
import { api, message } from './api';

type Kind = 'sync' | 'classify';
interface Job {
  id: string;
  kind: Kind;
  state: 'queued' | 'running' | 'succeeded' | 'failed' | 'cancelled';
  total?: number | null;
  related?: number;
  unrelated?: number;
  uncertain?: number;
  skipped?: number;
  filtered?: number;
  paused?: number;
  detail?: string;
  processed?: number;
  imported?: number;
  elapsedSeconds?: number | null;
}

export function active(job?: Job) {
  return job?.state === 'queued' || job?.state === 'running';
}

// Share one poll across both actions and keep following a sync off the Gmail page.
export function useJobs(gmail: boolean) {
  const [jobs, setJobs] = useState<Job[]>([]);
  const [error, setError] = useState('');
  const [revision, refresh] = useState(0);
  useEffect(() => {
    const controller = new AbortController();
    let timer: ReturnType<typeof setTimeout>;
    async function poll() {
      try {
        const rows = await api<Job[]>('/gmail/jobs', { signal: controller.signal });
        if (controller.signal.aborted) return;
        setJobs(rows);
        setError('');
        if (!gmail && !rows.some(job => job.kind === 'sync' && active(job))) return;
      } catch (e) {
        if (controller.signal.aborted) return;
        setError(message(e));
      }
      timer = setTimeout(poll, 1500);
    }
    void poll();
    return () => { controller.abort(); clearTimeout(timer); };
  }, [gmail, revision]);

  async function enqueue(kind: Kind, all = false, recovery?: { mailbox: string; message: string }) {
    const route = recovery ? "filtered" : kind + (all ? "-all" : "");
    const result = await api<Pick<Job, 'id' | 'state' | 'total'>>('/gmail/queue-' + route, { method: 'POST', body: JSON.stringify(recovery ?? {}) });
    setJobs(rows => [...rows.filter(row => row.kind !== kind), { ...result, kind }]);
    refresh(n => n + 1);
  }
  async function control(id: string, action: string) {
    await api('/gmail/classification-control', { method: 'POST', body: JSON.stringify({ id, action }) });
    refresh(n => n + 1);
  }
  return { control, sync: jobs.find(j => j.kind === 'sync'), classify: jobs.find(j => j.kind === 'classify'), enqueue, error };
}

export const Jobs = createContext<ReturnType<typeof useJobs> | null>(null);

export function JobButton({ kind, onComplete }: { kind: Kind; onComplete: () => void }) {
  const jobs = useContext(Jobs)!;
  const job = jobs[kind];
  const [sending, setSending] = useState(false);
  const [error, setError] = useState('');
  const [completed, setCompleted] = useState('');
  useEffect(() => {
    if (job && !active(job) && completed !== job.id) {
      setCompleted(job.id);
      onComplete();
    }
  }, [job, completed, onComplete]);

  async function submit(action: string) {
    setSending(true);
    setError('');
    try {
      if (action === 'next' || action === 'all') await jobs.enqueue(kind, action === 'all');
      else if (job) await jobs.control(job.id, action);
    }
    catch (e) { setError(message(e)); }
    finally { setSending(false); }
  }
  return <div className="job-action">
    <div className="gmail-actions">
      <Button variant={kind === 'sync' ? 'default' : 'outline'} disabled={sending || active(job)} onClick={() => submit('next')}>
        {kind === 'sync' ? 'Sync Gmail' : 'Classify next email'}
      </Button>
      {kind === 'classify' && <Button disabled={sending || active(job)} onClick={() => submit('all')}>Classify all</Button>}
    </div>
    {kind === 'classify' && job && (job.total ?
      <BatchProgress job={job} total={job.total} busy={sending} submit={submit}/> :
      <small role="status">{job.state}{job.detail && ' · ' + job.detail}</small>)}
    {error && <p role="alert">{error}</p>}
  </div>;
}

function BatchProgress({ job, total, busy, submit }: {
  job: Job; total: number; busy: boolean; submit: (action: string) => void;
}) {
  const done = job.processed ?? 0;
  const filtered = job.filtered ?? 0;
  const skipped = job.skipped ?? 0;
  const sent = done - skipped;
  const title = job.state === 'failed' ? 'Classification failed'
    : job.state === 'cancelled' ? 'Classification cancelled'
    : job.state === 'succeeded' ? 'Classification complete'
    : job.paused ? (job.state === 'running' ? 'Pausing after this email…' : 'Classification paused')
    : job.detail ? 'Retrying classification…' : 'Classifying emails…';
  return <section className="batch-progress" aria-label="Classification progress">
    <div><strong role="status">{title}</strong><span>{Math.floor(done * 100 / total)}%</span></div>
    <progress aria-label="Emails processed" max={total} value={done}/>
    <p>{done.toLocaleString()} of {total.toLocaleString()} processed · {(total - done).toLocaleString()} remaining</p>
    <p>{filtered.toLocaleString()} filtered locally · {sent.toLocaleString()} classified by AI
      {filtered > 0 && ' · ' + Math.round(100 * filtered / (filtered + sent)) + '% filtered'}</p>
    <p>{(job.related ?? 0).toLocaleString()} job-related · {(job.unrelated ?? 0).toLocaleString()} unrelated
      {!!job.uncertain && ' · ' + job.uncertain.toLocaleString() + ' uncertain'}
      {skipped > filtered && ' · ' + (skipped - filtered).toLocaleString() + ' unavailable'}</p>
    {job.state === 'failed' && <p role="alert">{job.detail}. Start another batch to process remaining emails.</p>}
    {active(job) && <div className="gmail-actions">
      <Button variant="outline" disabled={busy} onClick={() => submit(job.paused ? 'resume' : 'pause')}>
        {job.paused ? 'Resume' : 'Pause'}
      </Button>
      <Button variant="outline" disabled={busy} onClick={() => submit('cancel')}>Cancel</Button>
    </div>}
  </section>;
}

function Elapsed({ job }: { job: Job }) {
  const [seconds, setSeconds] = useState(job.elapsedSeconds ?? 0);
  useEffect(() => {
    setSeconds(job.elapsedSeconds ?? 0);
    if (!active(job)) return;
    const timer = setInterval(() => setSeconds(n => n + 1), 1000);
    return () => clearInterval(timer);
  }, [job.state, job.elapsedSeconds]);
  const pad = (n: number) => String(n).padStart(2, '0');
  return <span aria-label="Elapsed time">{pad(Math.floor(seconds / 60))}:{pad(seconds % 60)}</span>;
}

export function SyncProgress() {
  const { sync: job, error } = useContext(Jobs)!;
  if (error) return <p role="alert">Unable to refresh job status. Retrying…</p>;
  if (!job) return null;
  const syncing = active(job);
  const retry = job.state === 'queued' && job.detail && job.detail !== 'Continuing sync';
  const title = job.state === 'failed' ? 'Sync failed' : job.state === 'succeeded' ? 'Sync complete'
    : retry ? 'Retrying Gmail sync…' : 'Syncing Gmail…';
  return <section className="panel sync-progress" aria-label="Gmail sync">
    <div>
      <strong role="status">{title}</strong>
      {(syncing || job.elapsedSeconds != null) && <Elapsed key={job.id} job={job}/>}
    </div>
    {syncing && <div className="sync-track" role="progressbar" aria-label="Syncing Gmail"/>}
    {job.elapsedSeconds != null && <p>{(job.processed ?? 0).toLocaleString()} emails processed · {(job.imported ?? 0).toLocaleString()} new</p>}
    {job.state === 'failed' && <p role="alert">{job.detail}</p>}
  </section>;
}
