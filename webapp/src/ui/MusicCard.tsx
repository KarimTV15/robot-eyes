import { useEffect, useState } from 'react';
import type { CoverController, CoverStatus } from '../media/coverSync';

const STATE_TEXT: Record<CoverStatus['state'], string> = {
  idle: '',
  searching: 'Cover wird gesucht …',
  sending: 'Cover wird an den Roboter gesendet …',
  shown: 'Cover ist auf dem Roboter',
  notFound: 'Kein Cover gefunden',
  disabled: 'Cover-Suche ist ausgeschaltet',
  error: 'Cover konnte nicht geladen werden (offline?)',
};

export function useCovers(covers: CoverController | undefined): CoverStatus | null {
  const [s, setS] = useState<CoverStatus | null>(covers?.status ?? null);
  useEffect(() => covers?.subscribe(setS), [covers]);
  return s;
}

/** What plays on the iPhone (as the robot reports it) and the cover it got. */
export function MusicCard(props: { covers?: CoverController; connected: boolean }) {
  const s = useCovers(props.covers);
  const covers = props.covers;
  const [enabled, setEnabled] = useState(covers?.enabled ?? false);
  const np = s?.np ?? null;
  return (
    <section className="card" aria-label="Musik">
      <h3>Musik</h3>
      {np ? (
        <div className="now-playing">
          <div className="cover" aria-label={s?.preview ? 'Albumcover' : 'Kein Albumcover'}>
            {s?.preview ? <img src={s.preview} alt="" width={64} height={64} /> : <span aria-hidden>♪</span>}
          </div>
          <div className="np-text">
            <div className="np-title">
              {np.title || 'Unbekannter Titel'}
              {np.simulated && <span className="sim-badge">Simulation</span>}
            </div>
            <div className="np-artist">{[np.artist, np.album].filter(Boolean).join(' · ')}</div>
            {s && s.state !== 'idle' && <div className="np-state">{np.simulated && s.state === 'shown' ? 'Testbild (Simulation) ist auf dem Roboter' : STATE_TEXT[s.state]}</div>}
          </div>
        </div>
      ) : (
        <p className="hint" style={{ margin: '0 0 10px', fontSize: 14 }}>
          {props.connected ? 'Gerade wird nichts abgespielt – oder der Roboter hat noch keine Medieninformationen vom iPhone.' : 'Verbinde den Roboter, um zu sehen, was er gerade anzeigt.'}
        </p>
      )}
      {covers && (
        <label className="switch-row">
          <span>
            Albumcover laden
            <small>
              Sucht das Cover in Apples öffentlichem Musikkatalog (iTunes-Suche). Dafür werden Interpret und Album an Apple
              gesendet – nie deine Aufgaben. Aus: Der Roboter zeigt „Kein Cover verfügbar“.
            </small>
          </span>
          <input
            type="checkbox"
            role="switch"
            checked={enabled}
            onChange={(e) => {
              setEnabled(e.target.checked);
              covers.setEnabled(e.target.checked);
            }}
          />
        </label>
      )}
      <p className="hint" style={{ margin: '10px 0 0', fontSize: 13, lineHeight: 1.5 }}>
        Titel, Interpret und Wiedergabe holt sich der Roboter direkt vom iPhone (Apple Media Service) – das klappt nach dem
        Koppeln auch ohne diese App. Das Cover liefert iOS dabei nicht: Es kommt von dieser App, solange sie geöffnet und
        verbunden ist. Am echten iPhone noch nicht getestet.
      </p>
    </section>
  );
}
