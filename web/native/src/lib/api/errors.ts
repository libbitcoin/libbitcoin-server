/** The http status of a failed request, if any. */
export function errorStatus(error: unknown): number | undefined {
  if (!(error instanceof Error) || !('status' in error)) return undefined;
  return typeof error.status === 'number' ? error.status : undefined;
}

/** The server is configured without address queries (no address index). */
export class AddressQueriesDisabledError extends Error {
  constructor() {
    super('Address queries are disabled by server configuration.');
    this.name = 'AddressQueriesDisabledError';
  }
}

/** A short reason a request failed. */
export function failureReason(error: unknown): string {
  const status = errorStatus(error);
  if (status !== undefined) return `HTTP ${String(status)}`;
  if (error instanceof Error && error.message.startsWith('Request timed out')) return 'Timed out';
  if (error instanceof Error && error.name === 'ZodError') return 'Malformed response';
  if (error instanceof SyntaxError) return 'Malformed response';
  if (error instanceof TypeError) return 'Network error';
  return error instanceof Error && error.message ? error.message : 'Failed';
}
