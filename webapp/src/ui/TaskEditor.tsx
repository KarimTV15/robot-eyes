import { useEffect, useRef, useState } from 'react';
import {
  MAX_DESCRIPTION_CHARS,
  MAX_TITLE_CHARS,
  PRIORITIES,
  dateKey,
  formatDateTime,
  validateInput,
  type Priority,
  type Task,
  type TaskInput,
} from '../model/task';
import { ConfirmDialog } from './common';

const PRIO_LABEL: Record<Priority, string> = { low: 'Niedrig', normal: 'Normal', high: 'Hoch' };

export function TaskEditor(props: {
  task: Task | null; // null = new task
  onSave: (input: TaskInput) => Promise<void>;
  onDelete?: () => Promise<void>;
  onClose: () => void;
}) {
  const t = props.task;
  const [title, setTitle] = useState(t?.title ?? '');
  const [description, setDescription] = useState(t?.description ?? '');
  const [priority, setPriority] = useState<Priority>(t?.priority ?? 'normal');
  const [dueDate, setDueDate] = useState<string>(t?.dueDate ?? '');
  const [error, setError] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);
  const [confirmDelete, setConfirmDelete] = useState(false);
  const [confirmDiscard, setConfirmDiscard] = useState(false);
  const titleRef = useRef<HTMLInputElement>(null);

  const today = dateKey(new Date());
  const tomorrow = dateKey(new Date(Date.now() + 86_400_000));
  const dirty =
    title !== (t?.title ?? '') || description !== (t?.description ?? '') || priority !== (t?.priority ?? 'normal') || dueDate !== (t?.dueDate ?? '');

  useEffect(() => {
    if (!t) titleRef.current?.focus();
  }, [t]);

  const close = () => (dirty ? setConfirmDiscard(true) : props.onClose());

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'Escape' && !confirmDelete && !confirmDiscard) close();
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  });

  async function save(e?: React.FormEvent) {
    e?.preventDefault();
    const input: TaskInput = { title, description, priority, dueDate: dueDate || null };
    try {
      validateInput(input);
    } catch (err) {
      setError((err as Error).message);
      titleRef.current?.focus();
      return;
    }
    setBusy(true);
    try {
      await props.onSave(input);
      props.onClose();
    } catch (err) {
      setError((err as Error).message);
      setBusy(false);
    }
  }

  return (
    <div className="backdrop" onClick={close}>
      <form className="sheet" role="dialog" aria-modal="true" aria-label={t ? 'Aufgabe bearbeiten' : 'Neue Aufgabe'} onClick={(e) => e.stopPropagation()} onSubmit={save}>
        <div className="grabber" />
        <div className="sheet-head">
          <button type="button" className="text-btn" onClick={close}>
            Abbrechen
          </button>
          <h2>{t ? 'Aufgabe bearbeiten' : 'Neue Aufgabe'}</h2>
          <button type="submit" className="text-btn strong" disabled={busy || !title.trim()}>
            {t ? 'Speichern' : 'Hinzufügen'}
          </button>
        </div>

        <div className="field">
          <label htmlFor="title" className="visually-hidden">
            Titel
          </label>
          <input
            id="title"
            ref={titleRef}
            className="input title"
            placeholder="Was ist zu tun?"
            value={title}
            maxLength={MAX_TITLE_CHARS}
            autoComplete="off"
            enterKeyHint="done"
            onChange={(e) => {
              setTitle(e.target.value);
              setError(null);
            }}
          />
          {error && <p className="error-text">{error}</p>}
        </div>

        <div className="field">
          <label htmlFor="desc">Beschreibung</label>
          <textarea
            id="desc"
            className="textarea"
            placeholder="Optionale Details (bleiben auf diesem iPhone)"
            value={description}
            maxLength={MAX_DESCRIPTION_CHARS}
            onChange={(e) => setDescription(e.target.value)}
          />
        </div>

        <div className="field">
          <span className="label">Priorität</span>
          <div className="prio-picker" role="group" aria-label="Priorität">
            {PRIORITIES.map((p) => (
              <button type="button" key={p} aria-pressed={priority === p} onClick={() => setPriority(p)}>
                <span className={`prio-dot ${p}`} /> {PRIO_LABEL[p]}
              </button>
            ))}
          </div>
        </div>

        <div className="field">
          <label htmlFor="due">Fällig am</label>
          <div className="date-row">
            <button type="button" className="quick" aria-pressed={dueDate === today} onClick={() => setDueDate(today)}>
              Heute
            </button>
            <button type="button" className="quick" aria-pressed={dueDate === tomorrow} onClick={() => setDueDate(tomorrow)}>
              Morgen
            </button>
            <input id="due" type="date" lang="de-DE" aria-label="Fälligkeitsdatum wählen" className="input" value={dueDate} onChange={(e) => setDueDate(e.target.value)} />
            {dueDate && (
              <button type="button" className="quick" onClick={() => setDueDate('')}>
                Entfernen
              </button>
            )}
          </div>
        </div>

        {t && (
          <p className="meta-line">
            Erstellt am {formatDateTime(t.createdAt)}
            <br />
            Zuletzt geändert am {formatDateTime(t.updatedAt)}
          </p>
        )}

        <button type="submit" className="btn" disabled={busy || !title.trim()}>
          {t ? 'Änderungen speichern' : 'Aufgabe hinzufügen'}
        </button>
        {t && props.onDelete && (
          <button type="button" className="btn danger" onClick={() => setConfirmDelete(true)}>
            Aufgabe löschen
          </button>
        )}
      </form>

      {confirmDelete && (
        <ConfirmDialog
          title="Aufgabe löschen?"
          message={`„${t!.title}“ wird von diesem iPhone und vom Roboter entfernt.`}
          confirmLabel="Löschen"
          onCancel={() => setConfirmDelete(false)}
          onConfirm={async () => {
            setConfirmDelete(false);
            await props.onDelete!();
            props.onClose();
          }}
        />
      )}
      {confirmDiscard && (
        <ConfirmDialog
          title="Änderungen verwerfen?"
          message="Deine Änderungen an dieser Aufgabe gehen verloren."
          confirmLabel="Verwerfen"
          onCancel={() => setConfirmDiscard(false)}
          onConfirm={props.onClose}
        />
      )}
    </div>
  );
}
