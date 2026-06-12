/**
 * x402 test client for the ESP32 resource server.
 *
 * Flow:
 *   1. GET /sensor → 402 + PAYMENT-REQUIRED
 *   2. Client signs a USDC payment (via hosted facilitator / gasless fee payer)
 *   3. Retry with PAYMENT-SIGNATURE → 200 + sensor JSON + PAYMENT-RESPONSE
 */

import { config } from "dotenv";
import { AlgorandClient } from "@algorandfoundation/algokit-utils";
import { decodeTransaction, type AddressWithTransactionSigner } from "@algorandfoundation/algokit-utils/transact";
import { x402Client, wrapFetchWithPayment, x402HTTPClient } from "@x402/fetch";
import { ExactAvmScheme, ALGORAND_TESTNET_CAIP2, type ClientAvmSigner } from "@x402/avm";

config();

const DEFAULT_URL = "http://esp32-x402.local/sensor";

/** Resolve resource URL; migrate legacy /temperature path from older .env files. */
function resourceUrl(): string {
  const raw = process.env.RESOURCE_SERVER_URL ?? DEFAULT_URL;
  if (raw.includes("/temperature")) {
    const updated = raw.replace(/\/temperature\/?$/, "/sensor");
    console.warn(`RESOURCE_SERVER_URL uses deprecated /temperature — using ${updated}`);
    console.warn("Update client/.env: RESOURCE_SERVER_URL=" + updated);
    return updated;
  }
  return raw;
}

const url = resourceUrl();

/** Bridge algokit account signer to the x402 AVM client interface. */
function toX402Signer(account: AddressWithTransactionSigner): ClientAvmSigner {
  return {
    address: account.addr.toString(),
    signTransactions: async (txns, indexesToSign) =>
      Promise.all(
        txns.map(async (txn, i) => {
          // Facilitator may only need a subset of txns signed (e.g. skip fee-payer slot)
          if (indexesToSign && !indexesToSign.includes(i)) return null;
          const signed = await account.signer([decodeTransaction(txn)], [0]);
          return signed[0] ?? null;
        }),
      ),
  };
}

/** Derive payer account from mnemonic: 25-word legacy, or 12/24-word BIP39 HD (Pera/Defly). */
async function loadAccount(algorand: AlgorandClient, mnemonic: string) {
  const n = mnemonic.trim().split(/\s+/).length;
  if (n === 25) return algorand.account.fromSecret({ legacyMnemonic: async () => mnemonic });
  if (n === 12 || n === 24) {
    return algorand.account.fromSecret(
      { hdMnemonic: async () => mnemonic },
      { hdPath: { account: Number(process.env.HD_ACCOUNT ?? 0), index: Number(process.env.HD_INDEX ?? 0) } },
    );
  }
  throw new Error(`Unsupported mnemonic length: ${n}`);
}

async function main() {
  if (!process.env.AVM_MNEMONIC) throw new Error("Missing AVM_MNEMONIC");

  const algorand = AlgorandClient.testNet();
  const account = await loadAccount(algorand, process.env.AVM_MNEMONIC);
  const signer = toX402Signer(account);
  console.log(`Client → ${url}\nSigner: ${signer.address}`);

  const client = new x402Client();
  client.register(ALGORAND_TESTNET_CAIP2, new ExactAvmScheme(signer));

  // Handles 402, builds payment payload, retries automatically
  const response = await wrapFetchWithPayment(fetch, client)(url);
  if (!response.ok) {
    throw new Error(`HTTP ${response.status}: ${await response.text()}`);
  }

  // Settlement proof from PAYMENT-RESPONSE header (base64 facilitator result)
  const settled = new x402HTTPClient(client).getPaymentSettleResponse((h) => response.headers.get(h));
  console.log("Payment:", JSON.stringify(settled, null, 2));
  console.log("Sensor:", JSON.stringify(await response.json(), null, 2));
}

main().catch((e) => {
  console.error(e);
  process.exit(1);
});
