import { useQuery } from '@tanstack/react-query';
import { useServerConfiguration } from '@/lib/hooks/useBlockchainData';
import { PRICE_REFRESH_MS, pricedCoin, requestPrice, usePriceCurrency, type Price, type PricedCoin } from '@/lib/prices';

/** The coin of the node that prices apply to, null on a test network. */
export function usePricedCoin(): PricedCoin | null {
  const { data: configuration } = useServerConfiguration();
  return configuration ? pricedCoin(configuration.coin, configuration.network) : null;
}

export interface PriceState {
  price: Price | null;
  /** Unix seconds of the last request where no source answered, else null. */
  failed: number | null;
}

/** The price of the node's coin in the chosen currency, and when none answered. */
export function usePriceState(): PriceState {
  const coin = usePricedCoin();
  const currency = usePriceCurrency();
  const { data, dataUpdatedAt, isFetched } = useQuery({
    queryKey: ['price', coin, currency],
    queryFn: () => (coin && currency ? requestPrice(coin, currency) : null),
    enabled: coin !== null && currency !== null,
    staleTime: PRICE_REFRESH_MS,
    refetchInterval: PRICE_REFRESH_MS,
    retry: false,
  });
  if (!coin || !currency) return { price: null, failed: null };
  return { price: data ?? null, failed: isFetched && !data ? Math.floor(dataUpdatedAt / 1000) : null };
}

/** The price of the node's coin in the chosen currency, null while there is none. */
export function usePrice(): Price | null {
  return usePriceState().price;
}
