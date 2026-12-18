import { Jobs, RateLimitNotice, active, useJobs } from './JobButton';
import { Button } from '@/components/ui/button';
import { Badge } from '@/components/ui/badge';
import { Input } from '@/components/ui/input';
import { StrictMode, useEffect, useState } from 'react';
import { createRoot } from 'react-dom/client';
import { api, applications, date, label, message, statuses, type Page, type Summary } from './api';
import { RecordDialog } from './RecordDialog';
import './styles.css';
import { Analytics } from './Analytics';
import { Gmail } from './Gmail';
import { EmailDetail } from './EmailDetail';

const sorts = { updatedAt: 'Last updated', createdAt: 'Date added', companyName: 'Company', jobTitle: 'Job title' };
function readQuery() {
  const url = new URLSearchParams(location.search);
  const query = new URLSearchParams();
  if (url.get('q')) query.set('q', url.get('q')!);
  for (const s of statuses) if (url.getAll('status').includes(s)) query.append('status', s);
  const sort = url.get('sort');
  if (sort && Object.hasOwn(sorts, sort)) query.set('sort', sort);
  if (url.get('direction') === 'asc') query.set('direction', 'asc');
  for (const [key, limit] of [['page', 2147483647], ['pageSize', 100]] as const) {
    const n = Number(url.get(key));
    if (Number.isInteger(n) && n > 0 && n <= limit) query.set(key, String(n));
  }
  return query.toString();
}

function ThemeToggle() {
  const [light, setLight] = useState(() => document.documentElement.dataset.theme === 'light');
  const next = light ? 'dark' : 'light';
  const label = `Switch to ${next} mode`;
  function toggle() {
    document.documentElement.dataset.theme = next;
    setLight(!light);
    try {
      localStorage.setItem('follow.theme', next);
    } catch {
      // Keep the selected theme even when browser storage is unavailable.
    }
  }
  return <Button type="button" variant="outline" size="icon" aria-label={label} title={label} onClick={toggle}>
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
      {light ? <path d="M20.8 14.1A9 9 0 0 1 9.9 3.2a9 9 0 1 0 10.9 10.9Z"/> : <>
        <circle cx="12" cy="12" r="4"/>
        <path d="M12 2v2m0 16v2M2 12h2m16 0h2M5 5l1.5 1.5m11 11L19 19M5 19l1.5-1.5m11-11L19 5"/>
      </>}
    </svg>
  </Button>;
}

function App() {
  const [hash, setHash] = useState(location.hash);
  const route = /^#gmail(?:\/([1-9]\d{0,5})(?:\/([\w-]{1,128}))?)?$/.exec(hash);
  const classification = hash === '#gmail/classification';
  const gmail = Boolean(route) || classification;
  const page = Number(route?.[1] ?? 1);
  const emailId = route?.[2];
  const analytics = hash === '#analytics';
  const jobs = useJobs(gmail, classification);
  useEffect(() => {
    const change = () => setHash(location.hash);
    window.addEventListener('hashchange', change);
    return () => window.removeEventListener('hashchange', change);
  }, []);
  useEffect(() => {
    document.title = classification ? 'Email classification · Follow' : gmail ? 'Gmail · Follow' : analytics ? 'Analytics · Follow' : 'Application dashboard · Follow';
    window.scrollTo(0, 0);
  }, [gmail, analytics, emailId, classification]);

  return <>
    <header className="mast" id="dashboard"><div className="wrap">
      <strong className="brand">follow</strong>
      <nav aria-label="Main">
        <a href="#dashboard" aria-current={!gmail && !analytics ? 'page' : undefined}>Dashboard</a>
        <a href="#gmail" aria-current={gmail ? 'page' : undefined}>
          {active(jobs.sync) ? <span className="sync-spinner" role="img" aria-label="Sync in progress"/> : <svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" aria-hidden="true">
            <rect x="2" y="4" width="20" height="16" rx="3"/><path d="m3 6 9 7 9-7"/>
          </svg>}Gmail
        </a>
        <a href="#analytics" aria-current={analytics ? 'page' : undefined}>Analytics</a>
      </nav>
      <ThemeToggle/>
    </div></header>
    <RateLimitNotice job={jobs.classify} classification={classification}/>
    {emailId ? <EmailDetail key={emailId} id={emailId} page={page}/>
      : gmail ? <Jobs.Provider value={jobs}><Gmail classification={classification} page={page} returnToTable={!!route?.[1]}/></Jobs.Provider>
      : analytics ? <Analytics/> : <Dashboard/>}
  </>;
}

function Dashboard() {
  const [query, setQuery] = useState(readQuery);
  const params = new URLSearchParams(query);
  const selected = params.getAll('status');
  const page = Number(params.get('page') ?? 1);
  const size = Number(params.get('pageSize') ?? 25);
  const search = params.get('q') ?? '';
  const [input, setInput] = useState(search);
  const [revision, refresh] = useState(0);
  const [result, setResult] = useState<Page>();
  const [summary, setSummary] = useState<Summary>();
  const [listError, setListError] = useState('');
  const [summaryError, setSummaryError] = useState('');
  const [dialog, setDialog] = useState<string | null | undefined>();
  const [notice, setNotice] = useState('');
  function navigate(next: URLSearchParams, replace = false) {
    const url = new URL(location.href);
    url.search = next.toString();
    window.history[replace ? 'replaceState' : 'pushState'](null, '', url);
    setQuery(readQuery());
  }
  function update(key: string, value: string) {
    const next = new URLSearchParams(query);
    if (key !== 'page') next.delete('page');
    if (value) next.set(key, value); else next.delete(key);
    navigate(next);
  }
  function toggle(status: string) {
    const next = new URLSearchParams(query);
    next.delete('page');
    if (selected.includes(status)) next.delete('status', status); else next.append('status', status);
    navigate(next);
  }
  useEffect(() => {
    const back = () => { setQuery(readQuery()); setInput(new URLSearchParams(location.search).get('q') ?? ''); };
    window.addEventListener('popstate', back);
    return () => window.removeEventListener('popstate', back);
  }, []);
  useEffect(() => { setInput(search); }, [search]);
  useEffect(() => {
    const controller = new AbortController();
    setListError(''); setResult(undefined);
    api<Page>(applications + '?' + query, { signal: controller.signal }).then(data => {
      if (controller.signal.aborted) return;
      const pages = Math.max(1, Math.ceil(data.total / size));
      if (page > pages) {
        const next = new URLSearchParams(query);
        next.set('page', String(pages)); navigate(next, true);
      } else setResult(data);
    }).catch(e => { if (!controller.signal.aborted) setListError(message(e)); });
    return () => controller.abort();
  }, [query, revision, page, size]);
  useEffect(() => {
    const controller = new AbortController();
    setSummaryError(''); setSummary(undefined);
    api<Summary>('/dashboard', { signal: controller.signal }).then(setSummary)
      .catch(e => { if (!controller.signal.aborted) setSummaryError(message(e)); });
    return () => controller.abort();
  }, [revision]);
  function clear() { setInput(''); const next = new URLSearchParams(query); for (const key of ['q', 'status', 'page']) next.delete(key); navigate(next); }
  const pages = Math.max(1, Math.ceil((result?.total ?? 0) / size));
  const retry = <Button variant="outline" onClick={() => refresh(n => n + 1)}>Retry</Button>;
  return <>
    <main className="wrap"><div className="hero"><h1>Application dashboard</h1>
      <Button onClick={() => { setNotice(''); setDialog(null); }}><span aria-hidden="true">＋ </span>New application</Button></div>
      <section aria-labelledby="pipeline"><div className="section-title"><h2 id="pipeline">Pipeline overview</h2>
        <span>{summary ? summary.total + ' total' : '—'}</span></div>
        {summaryError && <p role="alert">{summaryError} {retry}</p>}
        <div className="pipeline">{statuses.map(s => <button key={s} className={'tile ' + s} aria-pressed={selected.includes(s)} onClick={() => toggle(s)}>
          <span><i/>{label(s)}</span><strong>{summary?.counts[s] ?? '—'}</strong></button>)}</div>
      </section>
      <section className="panel" aria-labelledby="list"><div className="list-head"><h2 id="list">Applications</h2>
        <span role="status">{notice}</span></div>
        <div className="toolbar"><form role="search" onSubmit={e => { e.preventDefault(); update('q', input); }}>
          <Input type="search" aria-label="Search applications" placeholder="Search applications…" value={input} onChange={e => setInput(e.target.value)}/><Button variant="outline" type="submit">Search</Button></form>
          <div className="sort"><select aria-label="Sort applications" value={params.get('sort') ?? 'updatedAt'} onChange={e => update('sort', e.target.value)}>
            {Object.entries(sorts).map(([key, name]) => <option value={key} key={key}>{name}</option>)}</select>
            <Button variant="outline" size="icon" aria-label={'Sort ' + (params.get('direction') === 'asc' ? 'descending' : 'ascending')} onClick={() => update('direction', params.get('direction') === 'asc' ? '' : 'asc')}>{params.get('direction') === 'asc' ? '↑' : '↓'}</Button></div></div>
        {(search || selected.length > 0) && <div className="filters"><span>{[search && '“' + search + '”', ...selected.map(label)].filter(Boolean).join(' · ')}</span><Button variant="outline" onClick={clear}>Clear filters</Button></div>}
        {listError ? <p className="empty" role="alert">{listError} {retry}</p> : !result ? <p className="empty" role="status">Loading applications…</p> : !result.items.length ?
          <div className="empty"><h3>{selected.length || search ? 'No matching applications' : 'No applications yet'}</h3>
          <p>{selected.length || search ? 'Try another search or clear the filters.' : 'Add your first application to start tracking its progress.'}</p></div> :
          <table><thead><tr><th>Job title / Company</th><th>Location</th><th>Status</th><th>Last updated</th></tr></thead>
          <tbody>{result.items.map(item => <tr key={item.id}><td><button className="record-link" onClick={() => { setNotice(''); setDialog(item.id); }}>{item.jobTitle}</button><small>{item.companyName}</small></td>
            <td data-label="Location">{item.location || '—'}</td><td><Badge className={'badge ' + item.status}>{label(item.status)}</Badge></td>
            <td data-label="Updated">{date(item.updatedAt)}</td></tr>)}</tbody></table>}
        <div className="pagination"><label>Rows per page <select value={size} onChange={e => update('pageSize', e.target.value)}>
          {[...new Set([10, 25, 50, 100, size])].sort((a, b) => a - b).map(n => <option key={n}>{n}</option>)}</select></label>
          <div><span>{result ? result.total + ' results · Page ' + page + ' of ' + pages : '—'}</span>
          <Button variant="outline" size="icon" aria-label="Previous page" disabled={!result || page <= 1} onClick={() => update('page', String(page - 1))}>‹</Button>
          <Button variant="outline" size="icon" aria-label="Next page" disabled={!result || page >= pages} onClick={() => update('page', String(page + 1))}>›</Button></div></div>
      </section>
    </main>
    {dialog !== undefined && <RecordDialog key={dialog ?? 'new'} id={dialog} close={() => setDialog(undefined)} changed={() => { setNotice('Changes saved'); refresh(n => n + 1); }}/>}
  </>;
}
createRoot(document.getElementById('root')!).render(<StrictMode><App /></StrictMode>);
