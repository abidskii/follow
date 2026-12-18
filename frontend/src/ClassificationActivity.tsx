import { useContext } from 'react';
import { Badge } from '@/components/ui/badge';
import { Jobs, active } from './JobButton';
import { label } from './api';

export interface Attempt {
  generation: string;
  position: number;
  attempt: number;
  stage: string;
  provider?: string;
  model?: string;
  subject?: string;
  sender?: string;
  elapsedMs: number;
  apiMs?: number;
  httpStatus?: number;
  outcome?: string;
  messageId?: string;
  response?: { kind: string; confident: boolean; company?: string; title?: string };
}

function duration(ms: number) {
  return ms < 1000 ? ms + ' ms' : (ms / 1000).toFixed(1) + ' s';
}

function Result({ item }: { item: Attempt }) {
  const result = item.response;
  const position = 'Email ' + item.position.toLocaleString();
  return <details className="activity-result">
    <summary>
      <span>{item.subject || position}</span>
      {result && <Badge variant="secondary">{label(result.kind.replaceAll('_', ' '))}</Badge>}
      <span>{item.outcome}</span>
      <small>{duration(item.elapsedMs)}</small>
    </summary>
    <div className="activity-info">
      <small>{position} · Attempt {item.attempt} · {item.stage}</small>
      {item.httpStatus != null && <p>HTTP {item.httpStatus} · {item.provider} / {item.model}
        {item.apiMs != null && ' · ' + duration(item.apiMs)}</p>}
      {result && <>
        <h3>Model response</h3>
        <pre>{JSON.stringify(result, null, 2)}</pre>
        {!item.messageId && <small>Company and job title omitted for discarded mail.</small>}
      </>}
      {item.messageId && <a className="record-link" href={'#gmail/1/' + encodeURIComponent(item.messageId)}>Read email →</a>}
      {item.outcome === 'Filtered locally' && <p>The local filter skipped this email before any model request.</p>}
    </div>
  </details>;
}

export function ClassificationActivity() {
  const { classify: job, reveal, setReveal, error } = useContext(Jobs)!;
  const entries = job?.activity ?? [];
  const current = !error && job?.state === 'running' && !entries[0]?.outcome ? entries[0] : undefined;
  const results = entries.filter(entry => entry.outcome);
  const running = active(job) && (!job?.paused || job.state === 'running');
  return <section className="panel activity" aria-labelledby="activity-heading">
    <div className="activity-heading">
      <h2 id="activity-heading">Classification activity</h2>
      <Badge variant={running && !error ? 'default' : 'secondary'}>
        {error ? 'Reconnecting' : running ? 'Live' : job?.paused ? 'Paused' : job ? label(job.state) : 'Idle'}
      </Badge>
    </div>
    <label className="activity-toggle">
      <input type="checkbox" checked={reveal} onChange={event => setReveal(event.target.checked)}/>
      Show sender and subject while classifying
    </label>
    <small>May show unrelated mail until the model replies. Resets when you leave this page.</small>
    {current ? <div className="activity-current">
      <div className="activity-heading">
        <strong role="status">Email {current.position.toLocaleString()} · {current.stage}</strong>
        <small>Attempt {current.attempt} · {duration(current.elapsedMs)}</small>
      </div>
      {reveal && current.sender != null && <p><strong>{current.subject || 'No subject'}</strong><br/>{current.sender}</p>}
      {current.model && <p>{current.provider} / {current.model}</p>}
    </div> : running && !error && <p role="status">{job?.detail || 'Waiting for the next email…'}</p>}
    <h3>Recent results</h3>
    {results.length > 0 ? <>
      <small>Last 10 attempts in this run. Expand a result for details.</small>
      {results.map(item => <Result key={job!.id + '-' + item.generation} item={item}/>)}
    </> : <p>Activity appears here as emails are processed. It clears on restart.</p>}
  </section>;
}
