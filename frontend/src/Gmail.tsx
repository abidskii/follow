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
  async function run(operation: 'connect' | 'sync' | 'disconnect') {
    setBusy(operation);
    setError('');
    setNotice('');
    try {
      if (operation === 'connect') {
        const { url } = await api<{ url: string }>('/gmail/connect', action);
        window.location.assign(url);
      } else if (operation === 'sync') {
        let more = true;
        while (more) {
          const page = await api<{ more: boolean }>('/gmail/sync', action);
          more = page.more;
        }
        setNotice('Sync complete.');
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
  return <section className="panel analytics" aria-labelledby="gmail">
    <h2 id="gmail">Gmail</h2>
    <p>{connection?.mailbox
      ? `${connection.mailbox} · ${connection.messages} imported messages`
      : 'Connect a mailbox to import message dates, senders, subjects, and previews with read-only access.'}</p>
    {connection && <div className="gmail-actions">
      {connection.connected
        ? <button disabled={!!busy} onClick={() => run('sync')}>{busy === 'sync' ? 'Syncing…' : 'Sync Gmail'}</button>
        : <button disabled={!!busy} onClick={() => run('connect')}>{connection.mailbox ? 'Reconnect Gmail' : 'Connect Gmail'}</button>}
      {connection.mailbox && !confirm && <button disabled={!!busy} onClick={() => setConfirm(true)}>Disconnect</button>}
      {confirm && <><p>Revoke access and delete all locally imported messages?</p>
        <button disabled={!!busy} onClick={() => run('disconnect')}>Confirm disconnect</button>
        <button disabled={!!busy} onClick={() => setConfirm(false)}>Cancel</button></>}
    </div>}
    {!!connection?.recent.length && <details>
      <summary>Recent imports ({connection.recent.length})</summary>
      <ul>{connection.recent.map(mail => <li key={mail.id} className="gmail-message">
        <strong>{mail.subject || 'No subject'}</strong>
        <small>{mail.sender} · {new Date(mail.receivedAt).toLocaleDateString()}</small>
        <p>{mail.snippet}</p>
      </li>)}</ul>
    </details>}
    {error && <p role="alert">{error} {!connection && <button onClick={() => { setError(''); setRevision(n => n + 1); }}>Retry</button>}</p>}
    <p role="status">{notice}</p>
  </section>;
}
