import { useEffect, useRef, useState } from 'react';
import {
  MAX_DESCRIPTION_CHARS,
  MAX_TITLE_CHARS,
  PRIORITIES,
  dateKey,
  validateInput,
  type Priority,
  type Task,
  type TaskInput,
} from '../model/task';
import { ConfirmDialog } from './common';

const PRIO_LABEL: Record<Priority, string> = { low: 'Low', normal: 'Normal', high: 'High' };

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
      <form className="sheet" role="dialog" aria-modal="true" aria-label={t ? 'Edit task' : 'New task'} onClick={(e) => e.stopPropagation()} onSubmit={save}>
        <div className="grabber" />
        <div className="sheet-head">
          <button type="button" className="text-btn" onClick={close}>
            Cancel
          </button>
          <h2>{t ? 'Edit Task' : 'New Task'}</h2>
          <button type="submit" className="text-btn strong" disabled={busy || !title.trim()}>
            {t ? 'Save' : 'Add'}
          </button>
        </div>

        <div className="field">
          <label htmlFor="title" className="visually-hidden">
            Title
          </label>
          <input
            id="title"
            ref={titleRef}
            className="input title"
            placeholder="What needs to be done?"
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
          <label htmlFor="desc">Notes</label>
          <textarea
            id="desc"
            className="textarea"
            placeholder="Optional details (stay on this phone)"
            value={description}
            maxLength={MAX_DESCRIPTION_CHARS}
            onChange={(e) => setDescription(e.target.value)}
          />
        </div>

        <div className="field">
          <span className="label">Priority</span>
          <div className="prio-picker" role="group" aria-label="Priority">
            {PRIORITIES.map((p) => (
              <button type="button" key={p} aria-pressed={priority === p} onClick={() => setPriority(p)}>
                <span className={`prio-dot ${p}`} /> {PRIO_LABEL[p]}
              </button>
            ))}
          </div>
        </div>

        <div className="field">
          <label htmlFor="due">Due date</label>
          <div className="date-row">
            <button type="button" className="quick" aria-pressed={dueDate === today} onClick={() => setDueDate(today)}>
              Today
            </button>
            <button type="button" className="quick" aria-pressed={dueDate === tomorrow} onClick={() => setDueDate(tomorrow)}>
              Tomorrow
            </button>
            <input id="due" type="date" className="input" value={dueDate} onChange={(e) => setDueDate(e.target.value)} />
            {dueDate && (
              <button type="button" className="quick" onClick={() => setDueDate('')}>
                Clear
              </button>
            )}
          </div>
        </div>

        {t && (
          <p className="meta-line">
            Created {new Date(t.createdAt).toLocaleString()}
            <br />
            Last changed {new Date(t.updatedAt).toLocaleString()}
          </p>
        )}

        <button type="submit" className="btn" disabled={busy || !title.trim()}>
          {t ? 'Save changes' : 'Add task'}
        </button>
        {t && props.onDelete && (
          <button type="button" className="btn danger" onClick={() => setConfirmDelete(true)}>
            Delete task
          </button>
        )}
      </form>

      {confirmDelete && (
        <ConfirmDialog
          title="Delete this task?"
          message={`"${t!.title}" will be removed from this phone and from the robot.`}
          confirmLabel="Delete"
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
          title="Discard changes?"
          message="Your changes to this task will be lost."
          confirmLabel="Discard"
          onCancel={() => setConfirmDiscard(false)}
          onConfirm={props.onClose}
        />
      )}
    </div>
  );
}
