import type { ReactNode } from 'react';
import { errorText } from '@/lib/error-text';

/** A failure of a page or a section, titled, with its error and any action. */
export function ErrorPanel({
  title,
  error,
  children,
}: {
  title: string;
  error?: unknown;
  children?: ReactNode;
}) {
  return (
    <div
      role="alert"
      className="border-accentSecondary/40 bg-accentSecondary/10 text-textPrimary rounded-xl border px-4 py-3 text-sm"
    >
      <p className="text-accent font-semibold">{title}</p>
      {error !== undefined && <p className="text-textMuted mt-1 break-words">{errorText(error)}</p>}
      {children !== undefined && <div className="mt-2">{children}</div>}
    </div>
  );
}

/** A failure within a list, form or table, one line. */
export function ErrorLine({ children, className = '' }: { children: ReactNode; className?: string }) {
  return (
    <p role="alert" className={`text-accentSecondary text-sm break-words ${className}`}>
      {children}
    </p>
  );
}
