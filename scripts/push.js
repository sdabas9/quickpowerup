#!/usr/bin/env node
// Push an EOS action via eosjs (bypasses cleos's ABI 1.2 issues).
// Usage: PRIVATE_KEY=... node push.js <contract> <action> '<json data>' [actor[@perm]]
//   defaults: auth = <actor inferred from data.payer if present>@active
//             ENDPOINT = http://jungle4.cryptolions.io
const { Api, JsonRpc } = require('eosjs');
const { JsSignatureProvider } = require('eosjs/dist/eosjs-jssig');
const fetch = require('node-fetch');
const { TextEncoder, TextDecoder } = require('util');

const ENDPOINT = process.env.CLEOS_URL || 'http://jungle4.cryptolions.io';
const PRIVATE_KEY = process.env.PRIVATE_KEY;
if (!PRIVATE_KEY) {
  console.error('set PRIVATE_KEY env var');
  process.exit(1);
}

const [contract, action, dataJson, authArg] = process.argv.slice(2);
if (!contract || !action || !dataJson) {
  console.error("usage: push.js <contract> <action> '<jsonData>' [actor[@perm]]");
  process.exit(1);
}
const data = JSON.parse(dataJson);
const inferred = data.payer || data.from || contract;
const [actor, perm = 'active'] = (authArg || `${inferred}@active`).split('@');

const sig = new JsSignatureProvider([PRIVATE_KEY]);
const rpc = new JsonRpc(ENDPOINT, { fetch });
const api = new Api({ rpc, signatureProvider: sig, textDecoder: new TextDecoder(), textEncoder: new TextEncoder() });

(async () => {
  try {
    const availKeys = await sig.getAvailableKeys();
    console.log('available keys:', availKeys);
    const signedOnly = await api.transact({
      actions: [{ account: contract, name: action, authorization: [{ actor, permission: perm }], data }],
    }, { blocksBehind: 3, expireSeconds: 30, sign: true, broadcast: false });
    console.log('signed tx signatures:', signedOnly.signatures.length);
    const result = await api.pushSignedTransaction(signedOnly);
    console.log('OK', result.transaction_id);
    if (result.processed && result.processed.action_traces) {
      for (const t of result.processed.action_traces) {
        console.log('  ', t.act.account, '<-', t.act.name);
        if (t.inline_traces) {
          for (const it of t.inline_traces) console.log('    inline:', it.act.account, '<-', it.act.name);
        }
      }
    }
  } catch (e) {
    console.error('FAILED:', e.message);
    if (e.json && e.json.error) console.error(JSON.stringify(e.json.error.details || e.json.error, null, 2));
    process.exit(1);
  }
})();
