import { useEffect, useRef, useState } from 'react';
import { api, message } from './api';

interface Job { id: string; kind: string; state: string; attempts: number; detail: string }
export function JobButton({ kind, onComplete }: { kind: 'sync' | 'classify'; onComplete: () => void }) {
  const [job, setJob] = useState<Job>();
  const [sending, setSending] = useState(false);
  const [error, setError] = useState('');
  const complete = useRef(onComplete);
  complete.current = onComplete;
  const [revision, refresh] = useState(0);
  useEffect(() => {
    const controller = new AbortController();
    let timer: ReturnType<typeof setTimeout>;
    let last: string | undefined;
    async function poll() {
      try {
        const rows = await api<Job[]>('/gmail/jobs', { signal: controller.signal });
        if (controller.signal.aborted) return;
        const current = rows.find(row => row.kind === kind);
        setJob(current);
        if (current?.state === 'succeeded' && last !== current.id) {
          last = current.id;
          complete.current();
        }
      } catch(e) { if (!controller.signal.aborted) setError(message(e)); }
      if (!controller.signal.aborted) timer = setTimeout(poll, 1500);
    }
    void poll();
    return () => { controller.abort(); clearTimeout(timer); };
  }, [kind,revision]);
  async function submit() {
    setSending(true); setError('');
    try { setJob(await api<Job>('/gmail/queue-' + kind, {method:'POST', body:'{}'})); refresh(n=>n+1); }
    catch(e) {setError(message(e));} finally {setSending(false);}
  }
  return <div><button disabled={sending || job?.state === 'queued' || job?.state === 'running'} onClick={submit}>
    {kind === 'sync' ? 'Sync Gmail' : 'Classify next email'}</button>
    {job && <small role="status">{job.state}{job.detail && ' · ' + job.detail}</small>}
    {error && <p role="alert">{error}</p>}</div>;
}
