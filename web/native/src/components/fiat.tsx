import type { ReactNode } from 'react';
import { usePrice } from '@/lib/hooks/usePrice';
import { formatFiat, formatPrice, type Price } from '@/lib/prices';
import { formatTimestamp } from '@/lib/utils/format';

/** What a price is and where it comes from, as the title of a value at it. */
export function priceTitle(price: Price): string {
  return `At ${formatPrice(price)} per ${price.coin}, the median of ${price.sources.join(', ')} at ${formatTimestamp(price.time)}`;
}

/** An amount of satoshis at the current price, nothing while prices are off. */
export function Fiat({
  sats,
  className = 'text-textMuted block text-xs font-normal',
  children,
}: {
  sats?: number | null;
  className?: string;
  children?: ReactNode;
}) {
  const price = usePrice();
  if (!price || typeof sats !== 'number') return null;
  return (
    <span className={`${className} tabular-nums`} title={priceTitle(price)}>
      ≈ {formatFiat(sats, price)}
      {children}
    </span>
  );
}
