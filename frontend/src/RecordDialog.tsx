import { useEffect, useRef, useState, type FormEvent } from 'react';
import { api, ApiError, applications, date, label, message, statuses, type Application, type Fields, type HistoryEntry, type Status } from './api';

const empty: Fields = { companyName: '', jobTitle: '', status: 'saved', location: null, description: null, jobUrl: null };
const names = { companyName: 'Company', jobTitle: 'Job title', status: 'Status', location: 'Location', description: 'Description', jobUrl: 'Job URL' };
const keys = Object.keys(names) as (keyof Fields)[];
type Mode = 'view' | 'edit' | 'delete';
type Props = { id: string | null; close: () => void; changed: () => void };

export function RecordDialog({ id, close, changed }: Props) {
  const dialog = useRef<HTMLDialogElement>(null);
  const [mode, setMode] = useState<Mode>(id ? 'view' : 'edit');
  const [record, setRecord] = useState<Application>();
  const [history, setHistory] = useState<HistoryEntry[]>([]);
  const [draft, setDraft] = useState<Fields>(empty);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [fieldErrors, setFieldErrors] = useState<Record<string, string>>({});
  const [latest, setLatest] = useState<Application>();
  const [reload, setReload] = useState(0);
  useEffect(() => {
    const el = dialog.current!;
    el.showModal();
    return () => el.close();
  }, []);
  useEffect(() => {
    if (!id) return;
    const controller = new AbortController();
    const options = { signal: controller.signal };
    Promise.all([api<Application>(applications + '/' + id, options),
      api<HistoryEntry[]>(applications + '/' + id + '/history', options)])
      .then(([item, entries]) => { setRecord(item); setDraft(item); setHistory(entries); })
      .catch(e => { if (!controller.signal.aborted) setError(message(e)); });
    return () => controller.abort();
  }, [id, reload]);

  function changeMode(next: Mode) {
    setLatest(undefined); setError(''); setFieldErrors({}); setMode(next);
    if (record) setDraft(record);
    if (next === 'view') {
      setRecord(undefined);
      setReload(n => n + 1);
    }
  }
  async function submit(event: FormEvent) {
    event.preventDefault();
    if (busy || latest) return;
    setBusy(true); setError(''); setFieldErrors({});
    try {
      if (mode === 'delete' && record) {
        await api(applications + '/' + record.id + '?version=' + record.version, { method: 'DELETE' });
      } else {
        const fields = Object.fromEntries(keys.filter(k => !record || draft[k] !== record[k]).map(k => [k, draft[k]]));
        await api(applications + (record ? '/' + record.id : ''), {
          method: record ? 'PATCH' : 'POST', body: JSON.stringify(record ? { ...fields, version: record.version } : fields),
        });
      }
      changed(); close();
    } catch (e) {
      setError(message(e));
      if (e instanceof ApiError) {
        setFieldErrors(e.fields);
        if (e.status === 409 && record) {
          try { setLatest(await api<Application>(applications + '/' + record.id)); }
          catch (readError) { setError(message(readError)); }
        }
      }
    } finally { setBusy(false); }
  }
  function reconcile() {
    if (!latest || !record) return;
    const edits = Object.fromEntries(keys.filter(k => draft[k] !== record[k]).map(k => [k, draft[k]]));
    setDraft({ ...latest, ...edits }); setRecord(latest); setLatest(undefined); setError('');
  }
  const title = !id ? 'New application' : mode === 'delete' ? 'Delete application?' : mode === 'edit' ? 'Edit application' : record?.jobTitle ?? 'Application details';
  return <dialog ref={dialog} aria-labelledby="dialog-title" onCancel={e => { e.preventDefault(); if (!busy) close(); }}>
    <header className="dialog-head"><h2 id="dialog-title">{title}</h2><button disabled={busy} onClick={close} aria-label="Close dialog">×</button></header>
    {error && <p role="alert" className="error">{error}</p>}
    {latest && <section className="conflict"><h3>Current saved values</h3>
      <dl>{keys.map(k => <div key={k}><dt>{names[k]}</dt><dd>{latest[k] ?? '—'}</dd></div>)}</dl>
      <button onClick={reconcile}>{mode === 'edit' ? 'Keep my edits on this version' : 'Review this version for deletion'}</button></section>}
    {id && !record ? error ? <button onClick={() => { setError(''); setReload(n => n + 1); }}>Retry</button> : <p role="status">Loading application…</p>
    : mode === 'view' && record ? <>
      <p className="company">{record.companyName}</p><span className={'badge ' + record.status}>{label(record.status)}</span>
      <dl><div><dt>Location</dt><dd>{record.location || '—'}</dd></div><div><dt>Created</dt><dd>{date(record.createdAt)}</dd></div></dl>
      {record.jobUrl && /^https?:\/\//i.test(record.jobUrl) && <a href={record.jobUrl} target="_blank" rel="noreferrer">Open job posting ↗</a>}
      {record.description && <section><h3>Description</h3><p className="plain">{record.description}</p></section>}
      <section><h3>Status history</h3><ol className="history">{history.map(h => <li key={h.id}><span>{h.fromStatus && label(h.fromStatus) + ' → '}{label(h.toStatus)}</span><time>{new Date(h.changedAt).toLocaleString()}</time></li>)}</ol></section>
      <footer><button className="danger-text" onClick={() => changeMode('delete')}>Delete</button><button className="primary" onClick={() => changeMode('edit')}>Edit application</button></footer>
    </> : <form onSubmit={submit}><fieldset disabled={busy}>
      {mode === 'delete' && record ? <p>This will permanently delete <strong>{record.jobTitle}</strong> at {record.companyName} and its status history.</p> :
        <div className="fields">{keys.map(k => {
          const common = { value: draft[k] ?? '', 'aria-invalid': !!fieldErrors[k],
            onChange: (e: React.ChangeEvent<HTMLInputElement | HTMLTextAreaElement | HTMLSelectElement>) =>
              setDraft({ ...draft, [k]: e.target.value || (k === 'jobTitle' || k === 'companyName' ? '' : null) }) };
          return <label key={k}>{names[k]}{(k === 'companyName' || k === 'jobTitle') && ' *'}
            {k === 'status' ? <select {...common}>{statuses.map((s: Status) => <option key={s} value={s}>{label(s)}</option>)}</select> :
             k === 'description' ? <textarea {...common} rows={4} maxLength={50000}/> :
             <input {...common} type={k === 'jobUrl' ? 'url' : 'text'} maxLength={k === 'jobUrl' ? 2048 : 255} required={k === 'companyName' || k === 'jobTitle'}/>}
            {fieldErrors[k] && <small className="error">{fieldErrors[k]}</small>}</label>;
        })}</div>}
      <footer><button type="button" onClick={() => record ? changeMode('view') : close()}>Cancel</button>
      <button className={mode === 'delete' ? 'danger' : 'primary'} disabled={!!latest}>{busy ? 'Saving…' : mode === 'delete' ? 'Confirm delete' : id ? 'Save changes' : 'Create application'}</button></footer>
    </fieldset></form>}
  </dialog>;
}
