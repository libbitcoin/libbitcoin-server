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

// The spinning circle of a loading indicator in svg, centered on x and y.
export function SvgSpinnerIcon({ x, y, radius = 5 }: { x: number; y: number; radius?: number }) {
  return (
    <g transform={`translate(${String(x)} ${String(y)})`} aria-hidden="true">
      <circle r={radius} fill="none" stroke="var(--theme-accent)" strokeOpacity={0.3} strokeWidth={2} />
      <path d={`M 0 ${String(-radius)} A ${String(radius)} ${String(radius)} 0 0 1 ${String(radius)} 0`} fill="none" stroke="var(--theme-accent)" strokeWidth={2}>
        <animateTransform attributeName="transform" type="rotate" from="0" to="360" dur="1s" repeatCount="indefinite" />
      </path>
    </g>
  );
}
