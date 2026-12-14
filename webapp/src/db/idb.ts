// Tiny promise wrapper around IndexedDB (no dependencies).

export function reqToPromise<T>(req: IDBRequest<T>): Promise<T> {
  return new Promise((resolve, reject) => {
    req.onsuccess = () => resolve(req.result);
    req.onerror = () => reject(req.error ?? new Error('Datenbankzugriff fehlgeschlagen'));
  });
}

export function txDone(tx: IDBTransaction): Promise<void> {
  return new Promise((resolve, reject) => {
    tx.oncomplete = () => resolve();
    tx.onabort = () => reject(tx.error ?? new Error('Datenbankvorgang abgebrochen'));
    tx.onerror = () => reject(tx.error ?? new Error('Datenbankvorgang fehlgeschlagen'));
  });
}

export function openDb(
  name: string,
  version: number,
  upgrade: (db: IDBDatabase, oldVersion: number, tx: IDBTransaction) => void,
  factory: IDBFactory = indexedDB,
): Promise<IDBDatabase> {
  return new Promise((resolve, reject) => {
    const req = factory.open(name, version);
    req.onupgradeneeded = (e) => {
      try {
        upgrade(req.result, e.oldVersion, req.transaction!);
      } catch (err) {
        req.transaction?.abort();
        reject(err);
      }
    };
    req.onsuccess = () => resolve(req.result);
    req.onerror = () => reject(req.error ?? new Error('Datenbank kann nicht geöffnet werden'));
    req.onblocked = () => reject(new Error('Die App ist in einem anderen Tab mit einer älteren Version geöffnet'));
  });
}
