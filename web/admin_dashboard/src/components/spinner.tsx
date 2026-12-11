// The spinning circle of a loading indicator, sized to the text beside it.
export function SpinnerIcon({ className = 'h-4 w-4' }: { className?: string }) {
  return (
    <span
      aria-hidden="true"
      className={`border-accent/30 border-t-accent inline-block shrink-0 animate-spin rounded-full border-2 align-middle motion-reduce:animate-none ${className}`}
    />
  );
}

// A loading indicator, with what is loading.
export function Spinner({ label, className = 'text-textMuted text-sm' }: { label: string; className?: string }) {
  return (
    <span role="status" className={`inline-flex items-center gap-2 ${className}`}>
      <SpinnerIcon className="h-[1em] w-[1em]" />
      {label}
    </span>
  );
}

