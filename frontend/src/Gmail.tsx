import { Badge } from '@/components/ui/badge';
import { AiSettings } from './AiSettings';
import { Button } from '@/components/ui/button';
import { JobButton, Jobs, SyncProgress } from './JobButton';
import { Reviews } from './Classification';
import { ClassificationActivity } from './ClassificationActivity';
import { ClassifiedEmails } from './ClassifiedEmails';
import { useContext, useEffect, useState } from 'react';
import { api, message } from './api';

interface Connection {
  mailbox: string | null;
  connected: boolean;
  messages: number;
}

const icons = {
  sync: <path d="M20 10a8 8 0 0 0-14-3L3 10m0-6v6h6M4 14a8 8 0 0 0 14 3l3-3m0 6v-6h-6"/>,
  classify: <path d="m10 4 2.4 6.6L19 13l-6.6 2.4L10 22l-2.4-6.6L1 13l6.6-2.4L10 4Zm9-3v6m-3-3h6"/>,
  settings: <><path d="M3 6h4m4 0h10M3 12h10m4 0h4M3 18h4m4 0h10"/>
    <circle cx="9" cy="6" r="2"/><circle cx="15" cy="12" r="2"/><circle cx="9" cy="18" r="2"/></>,
};

function ActionLabel({ icon, title, hint }: { icon: keyof typeof icons; title: string; hint: string }) {
  return <>
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.7"
      strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">{icons[icon]}</svg>
    <span>{title}<span aria-hidden="true">{hint}</span></span>
  </>;
}

const action = { method: 'POST', body: '{}' };
export function Gmail({ page, returnToTable, classification }: {
  page: number; returnToTable: boolean; classification: boolean;
}) {
  const jobs = useContext(Jobs)!;
  const [settings, setSettings] = useState(false);
  const [connection, setConnection] = useState<Connection>();
  const [busy, setBusy] = useState('');
  const [error, setError] = useState('');
  const [notice, setNotice] = useState('');
  const [confirm, setConfirm] = useState(false);
  const [revision, setRevision] = useState(0);
  useEffect(() => {
    const controller = new AbortController();
    api<Connection>('/gmail/status', { signal: controller.signal })
      .then(setConnection)
      .catch(e => { if (!controller.signal.aborted) setError(message(e)); });
    return () => controller.abort();
  }, [revision]);
  async function run(operation: 'connect' | 'disconnect') {
    setBusy(operation);
    setError('');
    setNotice('');
    try {
      if (operation === 'connect') {
        const { url } = await api<{ url: string }>('/gmail/connect', action);
        window.location.assign(url);
      } else {
        await api('/gmail/disconnect', action);
        setConfirm(false);
        setNotice('Gmail disconnected.');
      }
    } catch (e) {
      setError(message(e));
    } finally {
      setBusy('');
      setRevision(n => n + 1);
    }
  }
  const settingsDialog = settings && <AiSettings close={() => setSettings(false)}/>;
  const mailboxStatus = <>
    {error && <p role="alert">{error} <Button variant="outline" onClick={() => { setError(''); setRevision(n => n + 1); }}>Retry</Button></p>}
    {!connection && !error && <p role="status">Loading mailbox…</p>}
  </>;
  if (classification) return <main className="wrap gmail-page max-w-4xl">
    <div className="hero">
      <a className="record-link" href="#gmail">← Back to Gmail</a>
      <Button variant="outline" onClick={() => setSettings(true)}>AI settings</Button>
      {settingsDialog}
    </div>
    <section className="panel">
      <h1>Email classification</h1>
      {mailboxStatus}
      {connection && !connection.connected && <p>Connect your mailbox on the <a className="record-link" href="#gmail">Gmail page</a> to classify emails.</p>}
      {connection?.connected && <>
        <p>Classify the newest pending email or all pending messages in your Inbox.</p>
        <p>Your AI provider receives previews that pass the local filter. Only job-related previews are saved. Provider charges may apply.</p>
      </>}
      {jobs.error && <p role="alert">Unable to refresh job status. Retrying…</p>}
      {connection?.mailbox && <JobButton kind="classify" disabled={!connection.connected || !!jobs.error || !!error}
        onComplete={() => setRevision(n => n + 1)}/>}
    </section>
    {connection?.mailbox && <ClassificationActivity/>}
  </main>;
  return <main className="wrap gmail-page">
    <div className="hero"><h1>Gmail</h1></div>
    {mailboxStatus}
    {notice && <p role="status">{notice}</p>}
    {connection && <section className="panel mailbox" aria-label="Mailbox">
      <div>
        <div className="mailbox-title">
          <h2>{connection.mailbox || 'Connect your Gmail account'}</h2>
          <Badge variant="secondary">{connection.connected ? 'Connected' : connection.mailbox ? 'Reconnect required' : 'Not connected'}</Badge>
        </div>
        <p>{connection.mailbox
          ? connection.messages.toLocaleString() + ' Inbox messages indexed · Read-only access'
          : 'Sync stores only message IDs and dates. It cannot send, edit or delete your email.'}</p>
      </div>
      <div className="gmail-actions">
        {!connection.connected && <Button disabled={!!busy} onClick={() => run('connect')}>
          {connection.mailbox ? 'Reconnect Gmail' : 'Connect Gmail'}
        </Button>}
        {connection.mailbox && !confirm && <Button variant="outline" disabled={!!busy} onClick={() => setConfirm(true)}>Disconnect</Button>}
      </div>
      {confirm && <div className="gmail-actions">
        <p>Revoke access and delete all locally imported messages?</p>
        <Button variant="destructive" disabled={!!busy} onClick={() => run('disconnect')}>Confirm disconnect</Button>
        <Button variant="outline" disabled={!!busy} onClick={() => setConfirm(false)}>Cancel</Button>
      </div>}
    </section>}
    <section className="mail-tools" aria-label="Gmail actions">
      <JobButton kind="sync" disabled={!connection?.connected || !!busy || confirm || !!error}
        onComplete={() => setRevision(n => n + 1)}>
        <ActionLabel icon="sync" title="Sync Gmail" hint="Check for new Inbox emails"/>
      </JobButton>
      <Button asChild variant="outline">
        <a href="#gmail/classification">
          <ActionLabel icon="classify" title="Email classification" hint="Find job updates with AI"/>
        </a>
      </Button>
      <Button variant="outline" onClick={() => setSettings(true)}>
        <ActionLabel icon="settings" title="AI settings" hint="Choose a model and filter"/>
      </Button>
    </section>
    {settingsDialog}
    {connection?.mailbox && <SyncProgress/>}
    {connection?.mailbox && <>
      <ClassifiedEmails key={connection.mailbox} revision={revision} page={page} returnToTable={returnToTable}/>
      <Reviews key={'reviews-' + connection.mailbox} onReview={() => setRevision(n => n + 1)}/>
    </>}
  </main>;
}
