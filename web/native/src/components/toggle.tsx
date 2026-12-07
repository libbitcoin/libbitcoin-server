// A choice of one of several options, as a row of buttons.
export function Toggle<Value extends string>({
  label,
  options,
  value,
  onChange,
  disabled = false,
}: {
  label: string;
  options: ReadonlyArray<{ id: Value; label: string }>;
  value: Value;
  onChange: (value: Value) => void;
  disabled?: boolean;
}) {
  return (
    <div role="group" aria-label={label} className="flex flex-wrap">
      {options.map((option, index) => (
        <button
          key={option.id}
          type="button"
          aria-pressed={option.id === value}
          disabled={disabled}
          onClick={() => {
            onChange(option.id);
          }}
          className={`border px-3 py-2 font-medium disabled:pointer-events-none disabled:opacity-50 ${index > 0 ? '-ml-px' : 'rounded-l-md'} ${
            index === options.length - 1 ? 'rounded-r-md' : ''
          } ${
            option.id === value
              ? 'border-accent/40 bg-accentSecondary/20 text-accent'
              : 'border-accent/30 text-textMuted hover:text-accent hover:bg-accentSecondary/10'
          }`}
        >
          {option.label}
        </button>
      ))}
    </div>
  );
}
