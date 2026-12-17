import { useEffect, useRef, useState } from 'react';
import { Button } from '@/components/ui/button';
import { Input } from '@/components/ui/input';
import { api, message } from './api';

const providers = {
  ollama: 'Ollama',
  groq: 'Groq',
  openai: 'OpenAI',
  gemini: 'Google Gemini',
  openrouter: 'OpenRouter',
  server: 'Custom endpoint (server configuration)',
};
type Provider = keyof typeof providers;
type Settings = {
  filterMode: string;
  provider: Provider;
  model: string;
  saved: boolean;
  hasKey: boolean;
  serverAvailable: boolean;
};

export function AiSettings({ close }: { close: () => void }) {
  const dialog = useRef<HTMLDialogElement>(null);
  const [saved, setSaved] = useState<Settings>();
  const [provider, setProvider] = useState<Provider>('ollama');
  const [filterMode, setFilterMode] = useState('balanced');
  const [model, setModel] = useState('');
  const [apiKey, setKey] = useState('');
  const [busy, setBusy] = useState('');
  const [error, setError] = useState('');
  const [notice, setNotice] = useState('');
  const [confirmReset, setConfirmReset] = useState(false);
  const needsKey = provider !== 'ollama' && provider !== 'server';
  const keepKey = saved?.provider === provider && saved.hasKey;

  function populate(data: Settings) {
    setSaved(data);
    setProvider(data.provider);
    setFilterMode(data.filterMode);
    setModel(data.model);
    setKey('');
  }

  useEffect(() => {
    const el = dialog.current!;
    el.showModal();
    const controller = new AbortController();
    api<Settings>('/gmail/ai-settings', { signal: controller.signal })
      .then(populate)
      .catch(e => { if (!controller.signal.aborted) setError(message(e)); });
    return () => { controller.abort(); el.close(); };
  }, []);

  function clearFeedback() {
    setNotice('');
    setError('');
    setConfirmReset(false);
  }

  async function run(action: 'save' | 'test' | 'reset') {
    if (busy) return;
    clearFeedback();
    setBusy(action);
    try {
      const body = action === 'reset' ? {} : { provider, filterMode, model: model.trim(), apiKey: apiKey.trim() };
      const result = await api<Settings>('/gmail/ai-' + action, { method: 'POST', body: JSON.stringify(body) });
      if (action === 'test') {
        setNotice('Connection successful. The model returned a valid classification.');
      } else {
        populate(result);
        setNotice(action === 'save' ? 'AI settings saved.' : 'Server defaults restored.');
      }
    } catch (e) { setError(message(e)); }
    finally { setBusy(''); }
  }

  return <dialog ref={dialog} className="ai-settings" aria-labelledby="ai-title"
    onCancel={e => { e.preventDefault(); if (!busy) close(); }}>
    <div className="dialog-head">
      <h2 id="ai-title">AI settings</h2>
      <Button variant="ghost" disabled={!!busy} aria-label="Close AI settings" onClick={close}>×</Button>
    </div>
    {!saved && !error && <p role="status">Loading settings…</p>}
    {saved && <form onSubmit={e => { e.preventDefault(); void run('save'); }}>
      <fieldset className="fields" disabled={!!busy}>
        <p>Choose the model for email classification and cover letter drafts.</p>
        <label>Provider
          <select value={provider} onChange={e => {
            const next = e.target.value as Provider;
            clearFeedback();
            setProvider(next);
            setModel(next === saved.provider ? saved.model : next === 'groq' ? 'openai/gpt-oss-20b' : '');
            setKey('');
          }}>
            {Object.entries(providers).map(([id, name]) =>
              <option key={id} value={id} disabled={id === 'server' && !saved.serverAvailable}>{name}</option>)}
          </select>
        </label>
        <label>Model ID
          <Input required maxLength={200} autoComplete="off" spellCheck={false}
            placeholder={provider === 'ollama' ? 'Installed model name or tag' : 'Model ID from your provider'}
            value={model} onChange={e => { clearFeedback(); setModel(e.target.value); }}/>
        </label>
        {needsKey && <label>API key
          <Input type="password" required={!keepKey} autoComplete="new-password" maxLength={4096}
            placeholder={keepKey ? 'Leave blank to keep the saved key' : 'Enter your provider key'}
            value={apiKey} onChange={e => { clearFeedback(); setKey(e.target.value); }}/>
        </label>}
        {provider === 'groq' && <a href="https://console.groq.com/keys" target="_blank" rel="noopener noreferrer">
          Get a Groq API key
        </a>}
        <label>Email pre-filter
          <select value={filterMode} onChange={e => { clearFeedback(); setFilterMode(e.target.value); }}>
            <option value="off">Off</option>
            <option value="balanced">Balanced (recommended)</option>
            <option value="strict">Strict</option>
          </select>
        </label>
        <p>{filterMode === 'off' ? 'Send every pending message to the model.'
          : filterMode === 'strict' ? 'Only send messages with hiring signals. This can miss job updates.'
          : 'Skip clear signs of unrelated mail. Send uncertain messages to the model.'} Skipped previews are discarded.</p>
        <div className="ai-info">
          {needsKey ? <p>{providers[provider]} will receive email previews or draft inputs when you use those features. Usage charges may apply. Saved keys are encrypted.</p>
            : provider === 'ollama' ? <p>Start Ollama and install the model on a host reachable from Follow.</p>
            : <p>Uses the endpoint, protocol and credentials configured on the server.</p>}
          <p>Test connection sends a synthetic email only. It does not save changes.</p>
          {saved.hasKey && saved.provider !== provider && <p>Saving this provider removes the previous API key.</p>}
        </div>
        {saved.saved && (confirmReset ? <div className="gmail-actions">
          <p>Remove saved settings and any saved key?</p>
          <Button type="button" variant="destructive" onClick={() => run('reset')}>Confirm reset</Button>
          <Button type="button" variant="outline" onClick={clearFeedback}>Cancel</Button>
        </div> : <Button type="button" variant="ghost" onClick={() => setConfirmReset(true)}>Restore server defaults</Button>)}
      </fieldset>
      <footer>
        <Button type="button" variant="outline" disabled={!!busy} onClick={() => run('test')}>
          {busy === 'test' ? 'Testing…' : 'Test connection'}
        </Button>
        <Button type="submit" disabled={!!busy}>{busy === 'save' ? 'Saving…' : 'Save settings'}</Button>
      </footer>
    </form>}
    {error && <p role="alert">{error}</p>}
    {notice && <p role="status">{notice}</p>}
  </dialog>;
}
