import { Button } from '@/components/ui/button';
import { useEffect, useState } from 'react';
import { api, message, type ApplicationAnalytics, type Milestones } from './api';

const series = {
  submitted: 'Submissions',
  responded: 'First responses',
  interviewed: 'First interviews',
} satisfies Record<keyof Milestones, string>;
const percent = new Intl.NumberFormat(undefined, { style: 'percent', maximumFractionDigits: 1 });
const monthLabel = new Intl.DateTimeFormat(undefined, { month: 'short', year: 'numeric', timeZone: 'UTC' });

export function Analytics() {
  const [data, setData] = useState<ApplicationAnalytics>();
  const [error, setError] = useState('');
  const [retry, setRetry] = useState(0);
  const [metric, setMetric] = useState<keyof Milestones>('submitted');
  useEffect(() => {
    const controller = new AbortController();
    setError('');
    setData(undefined);
    api<ApplicationAnalytics>('/analytics', { signal: controller.signal })
      .then(result => { if (!controller.signal.aborted) setData(result); })
      .catch(e => { if (!controller.signal.aborted) setError(message(e)); });
    return () => controller.abort();
  }, [retry]);

  const max = Math.max(1, ...(data?.months.map(row => row[metric]) ?? []));
  return <main className="wrap">
    <div className="hero"><h1>Application analytics</h1></div>
    {error ? <p role="alert">{error} <Button variant="outline" onClick={() => setRetry(n => n + 1)}>Retry</Button></p> :
      !data ? <p role="status">Loading analytics…</p> : <>
        <dl className="metric-grid">
          <div><dt>Submitted applications</dt><dd>{data.totals.submitted}</dd>
            <dd className="metric-note">Applications marked applied or with a recorded employer response.</dd></div>
          <div><dt>Response rate</dt><dd>{data.responseRate === null ? '—' : percent.format(data.responseRate)}</dd>
            <dd className="metric-note">{data.totals.responded} of {data.totals.submitted} reached assessment, interview, offer, or rejection.</dd></div>
          <div><dt>Interview rate</dt><dd>{data.interviewRate === null ? '—' : percent.format(data.interviewRate)}</dd>
            <dd className="metric-note">{data.totals.interviewed} of {data.totals.submitted} reached interview.</dd></div>
        </dl>
        <figure className="panel analytics">
          <div className="chart-head"><figcaption>Application history <small>Last six months · UTC</small></figcaption>
            <select aria-label="History metric" value={metric} onChange={e => setMetric(e.target.value as keyof Milestones)}>
              {Object.entries(series).map(([key, name]) => <option value={key} key={key}>{name}</option>)}
            </select></div>
          <ol className="history-chart" aria-label={series[metric]}>{data.months.map(row =>
            <li key={row.month}><time dateTime={row.month}>{monthLabel.format(new Date(row.month + '-01T00:00:00Z'))}</time>
              <span className="bar-track" aria-hidden="true"><i style={{ width: (100 * row[metric] / max) + '%' }}/></span>
              <strong>{row[metric]}</strong></li>)}</ol>
        </figure>
      </>}
  </main>;
}
