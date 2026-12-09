import { StrictMode, useEffect, useState } from 'react';
import { createRoot } from 'react-dom/client';
import { api, applications, date, label, message, statuses, type Page, type Summary } from './api';
import { RecordDialog } from './RecordDialog';
import './styles.css';
import { Analytics } from './Analytics';
import { Gmail } from './Gmail';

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

function App() {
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
  const retry = <button onClick={() => refresh(n => n + 1)}>Retry</button>;
  return <>
    <header className="mast"><div className="wrap"><strong className="brand"><span className="mark" aria-hidden="true">f</span>follow</strong><span className="workspace">Application tracker</span><a className="analytics-link" href="#analytics">Analytics</a><a href="#gmail">Gmail</a></div></header>
    <main className="wrap"><div className="hero"><h1>Application dashboard</h1>
      <button className="primary" onClick={() => { setNotice(''); setDialog(null); }}><span aria-hidden="true">＋ </span>New application</button></div>
      <section aria-labelledby="pipeline"><div className="section-title"><h2 id="pipeline">Pipeline overview</h2>
        <span>{summary ? summary.total + ' total' : '—'}</span></div>
        {summaryError && <p role="alert">{summaryError} {retry}</p>}
        <div className="pipeline">{statuses.map(s => <button key={s} className={'tile ' + s} aria-pressed={selected.includes(s)} onClick={() => toggle(s)}>
          <span><i/>{label(s)}</span><strong>{summary?.counts[s] ?? '—'}</strong></button>)}</div>
      </section>
      <section className="panel" aria-labelledby="list"><div className="list-head"><h2 id="list">Applications</h2>
        <span role="status">{notice}</span></div>
        <div className="toolbar"><form role="search" onSubmit={e => { e.preventDefault(); update('q', input); }}>
          <input type="search" aria-label="Search applications" placeholder="Search applications…" value={input} onChange={e => setInput(e.target.value)}/><button>Search</button></form>
          <div className="sort"><select aria-label="Sort applications" value={params.get('sort') ?? 'updatedAt'} onChange={e => update('sort', e.target.value)}>
            {Object.entries(sorts).map(([key, name]) => <option value={key} key={key}>{name}</option>)}</select>
            <button aria-label={'Sort ' + (params.get('direction') === 'asc' ? 'descending' : 'ascending')} onClick={() => update('direction', params.get('direction') === 'asc' ? '' : 'asc')}>{params.get('direction') === 'asc' ? '↑' : '↓'}</button></div></div>
        {(search || selected.length > 0) && <div className="filters"><span>{[search && '“' + search + '”', ...selected.map(label)].filter(Boolean).join(' · ')}</span><button onClick={clear}>Clear filters</button></div>}
        {listError ? <p className="empty" role="alert">{listError} {retry}</p> : !result ? <p className="empty" role="status">Loading applications…</p> : !result.items.length ?
          <div className="empty"><h3>{selected.length || search ? 'No matching applications' : 'No applications yet'}</h3>
          <p>{selected.length || search ? 'Try another search or clear the filters.' : 'Add your first application to start tracking its progress.'}</p></div> :
          <table><thead><tr><th>Job title / Company</th><th>Location</th><th>Status</th><th>Last updated</th></tr></thead>
          <tbody>{result.items.map(item => <tr key={item.id}><td><button className="record-link" onClick={() => { setNotice(''); setDialog(item.id); }}>{item.jobTitle}</button><small>{item.companyName}</small></td>
            <td data-label="Location">{item.location || '—'}</td><td><span className={'badge ' + item.status}>{label(item.status)}</span></td>
            <td data-label="Updated">{date(item.updatedAt)}</td></tr>)}</tbody></table>}
        <div className="pagination"><label>Rows per page <select value={size} onChange={e => update('pageSize', e.target.value)}>
          {[...new Set([10, 25, 50, 100, size])].sort((a, b) => a - b).map(n => <option key={n}>{n}</option>)}</select></label>
          <div><span>{result ? result.total + ' results · Page ' + page + ' of ' + pages : '—'}</span>
          <button aria-label="Previous page" disabled={!result || page <= 1} onClick={() => update('page', String(page - 1))}>‹</button>
          <button aria-label="Next page" disabled={!result || page >= pages} onClick={() => update('page', String(page + 1))}>›</button></div></div>
      </section>
      <Analytics revision={revision}/>
      <Gmail/>
    </main>
    {dialog !== undefined && <RecordDialog key={dialog ?? 'new'} id={dialog} close={() => setDialog(undefined)} changed={() => { setNotice('Changes saved'); refresh(n => n + 1); }}/>}
  </>;
}
createRoot(document.getElementById('root')!).render(<StrictMode><App /></StrictMode>);
