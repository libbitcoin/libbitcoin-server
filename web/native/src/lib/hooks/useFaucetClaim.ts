import { useState } from 'react';
import { type Faucet, useBlockchainClient } from '@/lib/api/client';
import { faucetRefusal, loadClaims, saveClaim, type PaidClaim } from '@/lib/faucet';
import { useFaucetBalance } from '@/lib/hooks/useBlockchainData';
import { inferAddressType } from '@/lib/utils/address';

export type FaucetClaim =
  | { state: 'idle' }
  | { state: 'claiming' }
  | { state: 'paid'; txid: string; address: string }
  | { state: 'refused'; message: string };

/** A claim of the faucet as it is made, the claims paid to this browser and the faucet balance. */
export function useFaucetClaim(faucet: Faucet) {
  const client = useBlockchainClient();
  const [address, setAddress] = useState('');
  const [claim, setClaim] = useState<FaucetClaim>({ state: 'idle' });
  const [claims, setClaims] = useState<PaidClaim[]>(() => loadClaims(faucet.address));
  const balance = useFaucetBalance(Boolean(client.getFaucetBalance));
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
        void balance.refetch();
      },
      (error: unknown) => {
        setClaim({ state: 'refused', message: faucetRefusal(error, faucet.cooldownMinutes) });
      }
    );
  };

  return { address, payee, valid, own, claim, claiming, claims, balance, edit, submit };
}
