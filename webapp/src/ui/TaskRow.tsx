import { memo } from 'react';
import { dueState, formatDue, type Task } from '../model/task';
import { IconCalendar, IconCheck, IconFlag } from './icons';

export const TaskRow = memo(function TaskRow(props: { task: Task; now: number; onToggle: (t: Task) => void; onOpen: (t: Task) => void }) {
  const { task: t, now } = props;
  const due = dueState(t, now);
  return (
    <li className={`task${t.completed ? ' done' : ''}`} data-testid="task">
      <button
        className="check"
        data-priority={t.priority}
        role="checkbox"
        aria-checked={t.completed}
        aria-label={t.completed ? `„${t.title}“ wieder öffnen` : `„${t.title}“ als erledigt markieren`}
        onClick={() => props.onToggle(t)}
      >
        <IconCheck size={16} strokeWidth={3} color="#fff" />
      </button>
      <button className="task-body" onClick={() => props.onOpen(t)} aria-label={`„${t.title}“ bearbeiten`}>
        <div className="task-title">{t.title}</div>
        {t.description && <div className="task-desc">{t.description}</div>}
        {(t.dueDate || t.priority === 'high') && (
          <div className="chips">
            {t.priority === 'high' && !t.completed && (
              <span className="chip high">
                <IconFlag /> Hoch
              </span>
            )}
            {t.dueDate && (
              <span className={`chip${due === 'overdue' ? ' overdue' : due === 'later' || t.completed ? ' muted' : ''}`}>
                <IconCalendar /> {due === 'overdue' ? `Überfällig · ${formatDue(t.dueDate, now)}` : formatDue(t.dueDate, now)}
              </span>
            )}
          </div>
        )}
      </button>
    </li>
  );
});
