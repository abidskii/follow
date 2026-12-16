import { Badge } from '@/components/ui/badge';
import { AiSettings } from './AiSettings';
import { Button } from '@/components/ui/button';
import { JobButton, SyncProgress } from './JobButton';
import { Classification } from "./Classification";
import { useEffect, useState } from 'react';
import { api, message } from './api';

interface Connection {
  mailbox: string | null;
  connected: boolean;
  messages: number;
  recent: { id: string; sender: string; subject: string; snippet: string; receivedAt: string }[];
}

const action = { method: 'POST', body: '{}' };
export function Gmail() {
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
  return <main className="wrap gmail-page">
    <div className="hero">
      <div>
        <h1>Gmail</h1>
        <p>Sync your Gmail Inbox, find job updates and review application matches.</p>
      </div>
      <div className="gmail-actions">
        <Button variant="outline" onClick={() => setSettings(true)}>AI settings</Button>
        {connection?.connected && <JobButton kind="sync" onComplete={() => setRevision(n => n + 1)}/>}
      </div>
      {settings && <AiSettings close={() => setSettings(false)}/>}
    </div>
    {error && <p role="alert">{error} <Button variant="outline" onClick={() => { setError(''); setRevision(n => n + 1); }}>Retry</Button></p>}
    {notice && <p role="status">{notice}</p>}
    {connection?.mailbox && <SyncProgress/>}
    {!connection && !error && <p role="status">Loading mailbox…</p>}
    {connection && <section className="panel mailbox" aria-label="Mailbox">
      <div>
        <div className="mailbox-title">
          <h2>{connection.mailbox || 'Connect your Gmail account'}</h2>
          <Badge variant="secondary">{connection.connected ? 'Connected' : connection.mailbox ? 'Reconnect required' : 'Not connected'}</Badge>
        </div>
        <p>{connection.mailbox
          ? connection.messages.toLocaleString() + ' Inbox messages · Read-only access'
          : 'Follow reads message dates, senders, subjects and previews. It cannot send, edit or delete your email.'}</p>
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
    {connection?.mailbox && <div className="gmail-grid">
      <section className="panel" aria-labelledby="imports">
        <h2 id="imports">Recent imports</h2>
        {connection.recent.length === 0
          ? <p>{connection.connected ? 'Select Sync Gmail to import your Inbox. Spam, Trash and archived messages are excluded.' : 'Reconnect Gmail to import messages.'}</p>
          : <ul>{connection.recent.map(mail => <li key={mail.id} className="gmail-message">
              <strong>{mail.subject || 'No subject'}</strong>
              <small>{mail.sender} · {new Date(mail.receivedAt).toLocaleDateString()}</small>
              <p>{mail.snippet}</p>
            </li>)}</ul>}
      </section>
      <Classification key={connection.mailbox}/>
    </div>}
  </main>;
}
