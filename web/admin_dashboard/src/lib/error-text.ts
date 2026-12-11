import { z } from 'zod';

/** The text of an error, a malformed server response named by its field. */
export function errorText(error: unknown): string {
  if (error instanceof z.ZodError) {
    const path = error.issues.at(0)?.path.join('.');
    return path
      ? `The server response is malformed (${path}).`
      : 'The server response is malformed.';
  }
  if (error instanceof Error) return error.message;
  if (typeof error === 'string' && error) return error;
  return 'Unknown error.';
}
