import { Button } from '@/components/ui/button';
import { createContext, useContext, useEffect, useState } from 'react';
import { api, message } from './api';

type Kind = 'sync' | 'classify';
interface Job {
  id: string;
  kind: Kind;
  state: 'queued' | 'running' | 'succeeded' | 'failed';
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

  async function enqueue(kind: Kind) {
    const result = await api<Pick<Job, 'id' | 'state'>>('/gmail/queue-' + kind, { method: 'POST', body: '{}' });
    setJobs(rows => [...rows.filter(row => row.kind !== kind), { ...result, kind }]);
    refresh(n => n + 1);
  }
  return { sync: jobs.find(j => j.kind === 'sync'), classify: jobs.find(j => j.kind === 'classify'), enqueue, error };
}

export const Jobs = createContext<ReturnType<typeof useJobs> | null>(null);

export function JobButton({ kind, onComplete }: { kind: Kind; onComplete: () => void }) {
  const jobs = useContext(Jobs)!;
  const job = jobs[kind];
  const [sending, setSending] = useState(false);
  const [error, setError] = useState('');
  const [completed, setCompleted] = useState('');
  useEffect(() => {
    if (job?.state === 'succeeded' && completed !== job.id) {
      setCompleted(job.id);
      onComplete();
    }
  }, [job, completed, onComplete]);

  async function submit() {
    setSending(true);
    setError('');
    try { await jobs.enqueue(kind); }
    catch (e) { setError(message(e)); }
    finally { setSending(false); }
  }
  return <div className="job-action">
    <Button variant={kind === 'sync' ? 'default' : 'outline'} disabled={sending || active(job)} onClick={submit}>
      {kind === 'sync' ? 'Sync Gmail' : 'Classify next email'}
    </Button>
    {kind === 'classify' && job && <small role="status">{job.state}{job.detail && ' · ' + job.detail}</small>}
    {error && <p role="alert">{error}</p>}
  </div>;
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
