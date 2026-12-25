interface Pending<Result, Context> {
  resolve(result: Result): void;
  reject(error: Error): void;
  context: Context;
}

/** Correlate replies from a worker and reject pending operations when it stops. */
export class WorkerRequests<Result, Context = undefined> {
  #nextId = 1;
  #pending = new Map<number, Pending<Result, Context>>();

  request(send: (id: number) => void, context: Context): Promise<Result> {
    const id = this.#nextId++;
    return new Promise((resolve, reject) => {
      this.#pending.set(id, { resolve, reject, context });
      try {
        send(id);
      } catch (error) {
        this.#pending.delete(id);
        reject(error);
      }
    });
  }

  take(id: number): Pending<Result, Context> | undefined {
    const pending = this.#pending.get(id);
    this.#pending.delete(id);
    return pending;
  }

  reject(error: Error, matches: (context: Context) => boolean = () => true): void {
    for (const [id, pending] of this.#pending) {
      if (matches(pending.context)) this.take(id)?.reject(error);
    }
  }
}
