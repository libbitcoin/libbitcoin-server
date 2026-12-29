import { useEffect, useState } from 'react';
import { type Faucet, useBlockchainClient } from '@/lib/api/client';
import { errorText } from '@/components/error-notice';
import { claimWait, loadClaims, saveClaim, type PaidClaim } from '@/lib/faucet';
import { inferAddressType } from '@/lib/utils/address';

export type FaucetClaim =
  | { state: 'idle' }
  | { state: 'claiming' }
  | { state: 'paid'; txid: string; address: string }
  | { state: 'refused'; message: string };

/** When (ms) the limits of the faucet allow this client a claim, read anew on each change. */
export function useNextClaim(faucet: Faucet, ...changes: unknown[]): number | undefined {
  const client = useBlockchainClient();
  const [next, setNext] = useState<number>();
  const change = JSON.stringify(changes);

  useEffect(() => {
    let current = true;
    client.getFaucetState?.().then(
      (state) => {
        if (current) setNext(Date.now() + claimWait(state, faucet.amount) * 1000);
      },
      () => {
        if (current) setNext(undefined);
      }
    );
    return () => {
      current = false;
    };
  }, [client, faucet.amount, change]);

  return next;
}

/** A claim of the faucet as it is made and the claims paid to this browser. */
export function useFaucetClaim(faucet: Faucet) {
  const client = useBlockchainClient();
  const [address, setAddress] = useState('');
  const [claim, setClaim] = useState<FaucetClaim>({ state: 'idle' });
  const [claims, setClaims] = useState<PaidClaim[]>(() => loadClaims(faucet.address));
  const payee = address.trim();
  const claiming = claim.state === 'claiming';
  const own = payee === faucet.address;
  const valid = Boolean(inferAddressType(payee)) && !own;

  const edit = (value: string) => {
    setAddress(value);
    if (!claiming) setClaim({ state: 'idle' });
  };

  const submit = () => {
    if (!client.claimFaucet || claiming || !valid) return;
    setClaim({ state: 'claiming' });
    setAddress('');
    client.claimFaucet(payee).then(
      (txid) => {
        setClaim({ state: 'paid', txid, address: payee });
        setClaims(saveClaim(faucet.address, { txid, address: payee, time: Date.now() }));
      },
      (error: unknown) => {
        setClaim({ state: 'refused', message: errorText(error) });
      }
    );
  };

  return { address, payee, valid, own, claim, claiming, claims, edit, submit };
}
