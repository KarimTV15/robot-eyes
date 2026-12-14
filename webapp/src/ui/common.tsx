import { useEffect, useRef } from 'react';

export function ConfirmDialog(props: {
  title: string;
  message: string;
  confirmLabel: string;
  onConfirm: () => void;
  onCancel: () => void;
}) {
  const cancelRef = useRef<HTMLButtonElement>(null);
  useEffect(() => {
    cancelRef.current?.focus();
    const onKey = (e: KeyboardEvent) => e.key === 'Escape' && props.onCancel();
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [props]);
  return (
    <div className="dialog-wrap" role="presentation" onClick={props.onCancel}>
      <div className="dialog" role="alertdialog" aria-modal="true" aria-labelledby="dlg-title" aria-describedby="dlg-msg" onClick={(e) => e.stopPropagation()}>
        <div className="body">
          <h2 id="dlg-title">{props.title}</h2>
          <p id="dlg-msg">{props.message}</p>
        </div>
        <div className="actions">
          <button ref={cancelRef} onClick={props.onCancel}>
            Abbrechen
          </button>
          <button className="destructive" onClick={props.onConfirm}>
            {props.confirmLabel}
          </button>
        </div>
      </div>
    </div>
  );
}

export function Toast(props: { text: string; action?: { label: string; run: () => void }; onDone: () => void; ms?: number }) {
  const { onDone, ms = 4500 } = props;
  useEffect(() => {
    const id = setTimeout(onDone, ms);
    return () => clearTimeout(id);
  }, [onDone, ms]);
  return (
    <div className="toast" role="status">
      <span>{props.text}</span>
      {props.action && (
        <button
          onClick={() => {
            props.action!.run();
            onDone();
          }}
        >
          {props.action.label}
        </button>
      )}
    </div>
  );
}
