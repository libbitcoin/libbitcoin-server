import { expect, test } from 'vitest';
import {
  TX_CLASS_GROUPS,
  TxClass,
  isPoint,
  isPostQuantumScript,
  parseTransaction,
  scriptOps,
  tapscriptLeaf,
  transactionClasses,
  type RawTransaction,
} from '@/lib/utils/tx-classes';

const bytes = (hex: string) => Uint8Array.from(hex.match(/../g) ?? [], (pair) => Number.parseInt(pair, 16));
const size = (hex: string) => (hex.length / 2).toString(16).padStart(2, '0');
const parsed = (hex: string) => parseTransaction(bytes(hex)) as RawTransaction;
const classes = (hex: string) => transactionClasses(parsed(hex));
const has = (hex: string, flag: number) => (classes(hex) & flag) === flag;

// The classes that are not a feature or an address type.
const CONTENT =
  TxClass.postQuantum | TxClass.opReturn | TxClass.fakePubkey | TxClass.inscription | TxClass.fakeScripthash | TxClass.annex | TxClass.consolidation | TxClass.batchPayout;
const ADDRESSES = TxClass.p2pk | TxClass.p2ms | TxClass.p2pkh | TxClass.p2sh | TxClass.p2wpkh | TxClass.p2wsh | TxClass.p2tr;
const content = (hex: string) => classes(hex) & CONTENT;
const addresses = (hex: string) => classes(hex) & ADDRESSES;

// One input spending a null outpoint, version 2, no locktime.
const INPUT = `01${'00'.repeat(36)}00ffffffff`;
const outputs = (scripts: string[]) => size('00'.repeat(scripts.length)) + scripts.map((script) => `${'00'.repeat(8)}${size(script)}${script}`).join('');
const legacy = (scripts: string[]) => `02000000${INPUT}${outputs(scripts)}00000000`;
const witnessed = (items: string[], scripts: string[]) =>
  `020000000001${INPUT}${outputs(scripts)}${size('00'.repeat(items.length))}${items.map((item) => size(item) + item).join('')}00000000`;
const spending = (script: string) => `0200000001${'00'.repeat(36)}${size(script)}${script}ffffffff${outputs([P2WPKH])}00000000`;

const P2WPKH = `0014${'11'.repeat(20)}`;
const G = '79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798';
const G_Y = '483ada7726a3c4655da4fbfc0e1108a8fd17b448a68554199c47d08ffb10d4b8';
const NOT_X = 'ff'.repeat(32);
const CONTROL = `c0${'22'.repeat(32)}`;
const SIGNATURE = `30${'06'}${'02'.repeat(6)}01`;
const KEY = `02${G}`;
const push = (data: string) => size(data) + data;

// 09e306f923dc0a10fed526a7753a93cced536079bfc0073104fe1fdfc551059c
const PLAIN_SEGWIT =
  '02000000000101c981c38a835c10abd4a7cfb941f82694aafdf5274ed833c1a5f9c141b3371fc20000000000fdffffff019443020000000000160014c5982d8d43e74349e4359c5a3a9b2fe8b261c607014064d1d05296d8b8b387c50ec081426638cc55740362bc212ae63192b4613ac79960d477ff75c97ac0c392f94b7293576d319abc47a27b8d7a4b3e59e79332a8a400000000';

// 04dc73752da14545dd8c7ea24acf2b0d5a5b0b88ddd647e8862abe320c736270
const PLAIN_LEGACY =
  '02000000010a47bb88a464c4520cca5601cc35468ab8eb6e9971d633b1e7b2b10c745c364a000000006a473044022001d578324cd1f1d6faa89fe24fffda141b76c9be4e05c3e8e8af23e7b54f44d9022076e37ab324d6afebb243d52a5e271919b26b83ec73db2d8c57d0267786a6d3e8012102e1c1ab4402855b40be882d9970ad9705835ae57b4035e8df785455de47dfeb63fdffffff01cb2500000000000016001485fbff89ce6fd9cbdb983add493ac8f81ee889f880fb0e00';

// 38e9d1113efae1d8c9f980032d0b75fe6b7a4f63379841688b439aab561ab44f
const CONSOLIDATION =
  '02000000000105d8c4dfae19fb57d99f62190bd69deee1771197e5365811dbf855c799be6ceb50010000000001000080fa4d9d555a4ba89117ed9186a32d677523c2dc7214e016267aeb09a467aff8c0020000000001000080cef5c6e0774e4e59ad2d900451a811f1b2cf0f953c30f495fe98899f7d468cdc050000000001000080eed4f4791bfb5184cf7d8a4f30c546d3cc58f4b108ba49638a36970b30665d6a050000000001000080dd173676d47dee1c3978d842089042de037429100c4c5132a111921854689408000000000001000080015c082004000000002200202b79e0f910c819ca772d4809bd3f1d46346802b9952d327faad64e8fe7d75da9014088621014ec9488354b894663411392b05687990347072a9322a87dbf1ddc54e3fc66d7e1d1a5b3bb51c3048240f7d67835eb9d90aacc3eb1e2583fc56f04e9140140cdcae359aab6077e5becc20f8db5821bd4937792874fddfd8c0a85feb150d408e074d544474c3698d3f6103d8b854ba07173289432d3cdfa08e02dd30c1a68f40140d8bce6816d099204631f63ec174c3389efddde7e87c1feaaf8b95cbcf14371af93d6d6ab2c0634a915be4368d5e03eb9820ed71cdfb6629e3bb71eda053ad6970140bdda24c239695b161927243ecb75a35b3ef3d23988717b25f5858b8ab689184ba8be5eee13da54bccd3b846b490d74e92ede7ada2920aacea5261eae07fd9be00140293b4f9fa6ed1d5371ddda4fd6e7f220ffb1b6826b9e7e781f0ed65a07dcd4e94adbc9cd484bec1ee84a136f5ccb5644b5535fd2ed851849b301edc0c91ebdcc00000000';

// 0d4ea5143cd17142d83c2d7db902a99cddeee22615c3eb591c8248a03dd8627f
const OP_RETURN =
  '02000000000101c5c80af58ad2f8b65ca012ab49adee1b70600eda86f59340f9798a0d8b0ad4640000000000fdffffff021544030000000000225120f4d1080482e6f48cd5868e1f3eeb4269a2a5dd2a1539d5fa276062b450e061c00000000000000000156a5d1214011400ff7f818cec82d08bc0a88281d215014025bae2057764fab787b00e18733e49c836a579f43ea9b14af0cdc1925465fd0e03ff33ea15f6413adbc9c680ca3db25528402b48921e73d93b5ba36e65808ff200000000';

// 13e2d04ef5e0615180109a81562ae2cd176d455c87f37fc0c8621cecb7ad9671
const INSCRIPTION =
  '02000000000101b3e0a73337bc0acd51e2d75871169cf5f6bc40ab7fe3c83b151c056fef06c1670100000000fdffffff024a0100000000000016001480fc1c683960e1339edf315238b0698e47bb49d9efe264010000000022512029e9efaa23687cf6378a990604a7eaedf59b40c8a71c58d343557fb77861f6db0340a474a37783320525b878959112008d90d12e1865e86fd8d6fdce277381d3ae92b5003d6ee4dace07e547ac1fa9cb6b87ea8c63167213009ebfe3f5a6e9c582af4420d74d5f0d1e7578e5fb1b3b9efc0b976b2537e6807ae28e9418201aaffcfba525ac0063036f7264510a746578742f706c61696e000d3938313838392e6269746d61706821c0d74d5f0d1e7578e5fb1b3b9efc0b976b2537e6807ae28e9418201aaffcfba52500000000';

// 4efe7e5feffe3f6a06e7063201b6838b9991cc05cfc97e03331fca9121d00463
const FAKE_SCRIPTHASH =
  '020000000001014aef5d433a02d698557da120c83fe53b1378b2b337fcd3a593cf60e31bc78c750600000000fdffffff074a01000000000000220020007741434d4501001400789c0160009fff011000084341524f5553454c0204004a01000000000000220020080000000000000001030800010004100000050800010006080001000710000d4a01000000000000220020696d6167652f7376672b786d6c08110020b160b92c4ed86328df23a5600e3bb14a01000000000000220020d33c14714067e9918ac3a6041e2fd93fafc3b616876873c75a000000000000004f22000000000000225120eda3f44798e2a15351a2881422165527dab446c71120ecc85260ddefd3e8b30c7803000000000000160014b9034eaf3a6cadd9b8687bdc95fa4e2e696ad3495ffc010000000000160014da7213cb0aaf5261fa3f9123f74bea5aaa1694190247304402203bc9c0a52275f685e75e0d4b32e595b23bf5559ccab7041a0c601c8c4c473ad8022074559ac11b03a132d0dba57ba0455a6dcb01bd90b8b270036e32b60a4ee9adcb01210398e037cd1c2e520103fdfe75ce09c5dfcd998c44dc72bb7b8ef375ce4c0be4e300000000';

// a5a17dfe3ee6a4a6562a38b08cbc1fe535f2bd9f2ebff7d27387a27195b35a3e
const POST_QUANTUM =
  '020000000001015dd07e95ce25ee2b113f500767147be5e14729f9d3eabee27af65fee42871f31090000000009000080010705000000000000160014438e1ff988cbd6eddeb9f2c9a8277fd443576281334830450221009209a14c25200505f385a9ddbd2b3fea0f973a90ff1b2d5d05d16ba5e159b45402205765a0855a955387af232d6381b945c398bca86338921fdf8496fa01253ca548013b303802153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c63021f017aca6dc5d81dbf4cd458ce3f90f7b73df51a3f03abff57730544aeb22c0101210293b861bb076d4637e4ad586017bb09f5044de6c7a0cc3bac8f44415819bc63773c303902153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c6302203fb0c0363152a235619b720a2da0bea18dcdb1afc8bd48d956404e082ef411a4012102791b0f1a4858cf029818cc3b36289ec95220f0f9df0bdde3c33aded0029c6642013a3b303802153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c63021f6eaf932b66dc481f1b322f40698f5161d08a3b39e7ed8715e6ec36e2200166012102efa9181ec8adeb4cef6bce012f4122ab8fa528d40572a2372a98a5d29233c32a3c303902153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c630220778cbc7ee0b0abd140cad053614a0ff173a19c3e206ede78f76931532588838c012102244f5c1033656b8b3a161c1a58c69628c2bfd95fad214796078cf1febea44a7c01253b303802153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c63021f57bce744746e23cf69c8f47bb1c191858fabbc6375fbb6aacea7d0d6e7c5760121027ab2db71a960bd231676f4ff7e4575528abe321e248a20f57bbe2e184ebf7e4a3c303902153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c6302207e34a7918622e272acece776dd05026372734e9be121b228d59bb46a068cdd4b0121022c2676478c55e9df858a4ac86302c980865e2c04bbaca1bf798d5631e5f09a1e01433b303802153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c63021f1f73ab9fc5aff198e964cbf7d9dae6c8ccf85448013f0ef1b7a5fd41596953012103ae28d7124a8ce2cde23f4ef9f7178ae305126a785421711fc1ca9d45d01dd9673c303902153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c630220760e331d5a4f2f48c5a2bda3c92d7aa57e9a1aba11d7e9c715d69fce994062840121039696f87c4a05de7036218edeac70c723ca2073ff32e9a86beab86b5d49e3fca5011a3b303802153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c63021f5e32feca84aaa4d1780fc52bcac7c1c4300e243dad4a96f9f29c6cce70d17201210335d11bfecfd7674bc2b8c6699a27dc7d98ff6106938875caca591711c233eab93c303902153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c6302204a93ff2555d236d0859f44fe0259b93ef1c3dad52d00c30947edf66d0834b296012103d5b8bcf83d4f3aafcb786cc1bba05784f24cc494e7b70c501678a6240f7e75b901302030022cdc34544fafcdae1b1208fbc5905217eba85af5320e013da95d95c923e93b303802153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c63021f10e526cb06750bb13e671fab7ad54d7f64c5fbcca0d49966f831e0f5269bca0121035d602ce267e4873d508217387e5b63476fb803baff2910ff3a8226bcba45685c3c303902153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c630220446c6be754ce123dfcb04b28b1ad19595b5b86fdb2c24897cdc35c504e19fe590121037cc30d0db8104926b4bb384975cd10d7dab31ee46c34d1de7ae7771ba66ad140013b20ac17dafcde5b1c5aa4382983a7c483d6da5176ab14dece94cd1de002584e99143b303802153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c63021f3bf2589eaea38d6e4bd34075620fe40a42defca18798acf9adc14627d27ee6012103079b52e2991616d27bc7df1d0fdcd6a1e5fb4c851a6d741d0f0dcb23048ebf4a3c303902153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c63022060fd8dd891919e3280953ab5b362c945dab62bef30ff8c33a0ad6d25c33d8e9101210326cd75ffb95d3b8e9c8717e49a155d55fe22571268bcbed188875589e36b1a9e0118202540136bce5c3a5e01c1faf0818606c1227589c6e6f70013613ddd3c2b2f18c93b303802153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c63021f4a2f74a58f33b272eeb55bf673b7676eadc9efe0a132174df16706b38218a5012102a48f298abdd38403955ecb7ed615175ecca779d283166d2fbf47f257c5dd59e03c303902153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c6302206c45f89cbac2cc0aed598f0daccdd7d153356f5f1ea21d4b8b3ed1773e0620720121035203f04cb75197c0aa5ba992eba5b3f374e4cebb082e0a6acdbd2d0af375ed0b0149203236c6ef5286b8733ef2d41e8d19c02eec674ccaec03bfb6c6390cedd0e3bca538303502153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c63021c5bae5b7163946e663ac1f6be3ebff9198ae276325f51edd3f39dd25a0121034ffcf84da9575ebd4810811d2be97d1e0fa49fbdad567dca2544727fb8d727f23c303902153b78ce563f89a0ed9414f5aa28ad0d96d6795f9c6302204ddc1b9f83987078de55924a68c21a534077477164ffc48dae2cfe3dfa012d5f01210235531e21281b7160c7ec1f767a5973711b5c27536b14408ca6e51c82678349b3010efdc107147c07222323b9c57a8fc427184a33c60c9236f641146e4b9cde30e03485e52bc23f33864e93e317d80114a93ba4ef3b0163db8d29c7843c18684943ae759a1477ea533eb46b125aa272879f07e3195f7416cf811402cd9d9f737f199af1ef52d66a17499520705fa1145648690cde97b04c7102f8991a3e762533a10a7f1427854969d5ebfc530a397458f939540f0086898514b0a1aa64f92ee8d4510a01f9bc554285954a10b314098662b59a17c74d0ab4771f79e2bcd9491b686f14dc17135c76da3e64ac1f6a00af356bd58ff10ca61450c11c8b16f64f1daee9c720e2d070ff004d65b214e03fb0227288f3543b9d21febb661d32a5e015631454a41905579ebd33ba4f016db9b14a9c9ab469f5142d7833810662957f79145e4b57dd51c4335a24c4148bb935e824a1149e1e74aed563c62d3455a470a314ca02eeab0b1d4a67e5e5db709311ac966a8c724814e134816466ce7073ee043310b8c69ae75c9dabb11497ea8946571e8469da79252c35437bf7bf20da9e149a75e7c63940fd6855149771e49014e819ef964b14e5e3956f31907cf254e3eae430077abeae2fcd4b14c663e91bb3773e81457d0bb84026b4e5be29608514f570a14fccf1b41381eabb2f77ff1bf8fdcbca261497780d0504b5fc38f22dd2eb91c68d53b8198a7e147988bef6508fc4b2452353a2762f38ec97deb72e14463d52583dcf4757c7b48aca07fc008bf3a1ba6a140c26edb0e1bdc1d49e73f51c848d5860050ccd2b1482806076d534c646373a3969310885e9320637201422f9dedcb68980536674009374eb81efbe25d3d314e22e4eec9ea3de5af8003242aebeb87f5afa1de614b20d990760bd57fb2ff433d2d1b97ecbdeadb3b614ac73a2de7e4e3d4c0e8d98ed6cc9cae280cf610114fcc4f66159353d53242d722fe8608682a7aa849c148ac49e1f2bfb7b5b6a78be7d5831f348e047d2cf14e9aed202e06bd4fa344671d59e7f6432cc335bf7147c507a03f0cd2ee7017d61894c55b9d45546ecfb14edfb8c91342ea5ef542f26e59513ab47957c1aae14022b43fe5943096926d4edadb892a0fb9d2caa6d143b0a069a81e015d542d7e1593bda67fac4df019d14d9ad890596618187c1dbe72809db2510626ee4da14724ea2cd5eeb8b8d19b3c534b7cbd7eadb079b5d14df36d56f4adb09ae2732bcaf0d7d77e8d98e12fe14b0152d27cfa78e05e08fa06f62f2af9a6b7701d114a66de6984008f4ed804d8291cf4342f5e845fecd1446fdbfa254bf409d327a7a52681c3538a5ebf1ef145dd33856d94a4a3d88b7c7f0e8a9021245867f02141f577ae059bb7ec40df1b2d5ef730f4189926f3214c82831135f5417e8b0b14da60a1d0c9e1976883214f17c273459a00a7add1ab0eec7cdfe63fe0f101914257fe3a2be42e7cc80a8059b51e54fd4ac68ccdf1499b64df8443f38725824dd643578f4bebac804981424cc0fc05743871e4071912efb69df502c6fb9c614a82ec990bb287265ad3bad8dbb8bb5fc2350615c1410b9680671ffebd18b8d9c1c49b954c9f9a7722714f929d4bac961b6819c4a32503535d351de39b01714e47be384821637091f4f29464f08c0353ab6e623144080bae2e120358e9eb213ca459ad41210c14e2414918f6bec5d49fbfac1350815a98444f4e36498cc14cd5d3d57793bf50f1585bc1fe010fe584ff3852b144ae8807593da6c7ccaa0aa0787e16dcc97bf5815140cac1495bb0c275e63500f2fde632f8d5a3fd59f14b11872a4d9960b56c8401709b175046337a5354a142bb5a238e252edabe2c0c6f2e8dbecc432c21ac114e6fe395a9a10de2c407e9ce301c39c6ed32e8bef14f6e486674d395f094240e2edd40960e58dc08651145b09ab7cf023c64967daa3a740634f1f299417b814ac1e36b20d00d6437d684e10e1f478cf207f2ed31491a8fe7c52c52eba1173b0419a6588bbf3d2a48b14ce65934156da8bbef4626e060eb97b3350e8bec714ed35bd8880bf32e8fcd386409db320b7322ce8d614f62916a14f116959f738628cda6c349cc25f795a1482bf80e1a73ad0542868202146d1fdf0219926c3140deadbf3de42689f861ad6cfe4c769158ce04a4414a8b607f2e6aed11c5f860da325c4a5a902729f2414724477a751b1fccd2b4feb47670eeffbcffb350c14a76bfa68545e1e6a34ad13a739273af7d33f6bb314b849ecc5dd3e9b4fbfd579f25db46fb53e7eedc814cd417733bcd020737a65731a94bbf2e1e2822068147867e526dbf5dd136345115f3d96524fc5d21a7a144af651734fbbb5ff608d7d9cad322b864f56958c014f797a015179a988014e7a7a01527aa6880151797a015379a98801507a51937a01547aa6880153797a015579a98801527a52937a01567aa6880155797a015779a98801547a53937a01587aa68801577a7a015879a988015a7a7a015b79a988015d7a7a015e79a98801607a7a016179a98801637a7a016479a9886d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d6d785379ad53798201388878adabadad785379ad537982013b8878adabadad785379ad537982013b8878adabadad785379ad537982013b8878adabadad785379ad537982013b8878adabadad785379ad537982013b8878adabadad785379ad537982013b8878adabadad785379ad537982013b8878adabadad785379ad537982013b8878adabadad2103b2cfcaed8581fcac4b16ef364ef0e5e30e8de76fbc6ebb75843c3217f3599483ac2e41363d';

test('tx_classes__parse_transaction__witness__inputs_outputs_and_witness', () => {
  const tx = parsed(PLAIN_SEGWIT);
  expect(tx.inputs.length).toBeGreaterThan(0);
  expect(tx.inputs[0].witness.length).toBeGreaterThan(0);
  expect(tx.outputs.length).toBeGreaterThan(0);
});

test('tx_classes__parse_transaction__legacy__no_witness', () => {
  expect(parsed(PLAIN_LEGACY).inputs.every((input) => input.witness.length === 0)).toBe(true);
});

test('tx_classes__parse_transaction__truncated_or_trailing__undefined', () => {
  expect(parseTransaction(bytes(PLAIN_SEGWIT.slice(0, -2)))).toBeUndefined();
  expect(parseTransaction(bytes(`${PLAIN_SEGWIT}00`))).toBeUndefined();
  expect(parseTransaction(bytes(''))).toBeUndefined();
});

test('tx_classes__parse_transaction__count_past_end__undefined', () => {
  expect(parseTransaction(bytes(`02000000ff${'ff'.repeat(8)}`))).toBeUndefined();
});

test('tx_classes__transaction_classes__plain__none', () => {
  expect(content(PLAIN_SEGWIT)).toBe(0);
  expect(content(PLAIN_LEGACY)).toBe(0);
});

test('tx_classes__transaction_classes__mainnet__reference_flags', () => {
  expect(content(CONSOLIDATION)).toBe(TxClass.consolidation);
  expect(classes(OP_RETURN) & TxClass.opReturn).toBe(TxClass.opReturn);
  expect(classes(INSCRIPTION) & TxClass.inscription).toBe(TxClass.inscription);
  expect(classes(FAKE_SCRIPTHASH) & TxClass.fakeScripthash).toBe(TxClass.fakeScripthash);
  expect(content(POST_QUANTUM)).toBe(TxClass.postQuantum);
});

test('tx_classes__transaction_classes__four_inputs_to_one__not_consolidation', () => {
  const four = `02000000${'04'}${`${'00'.repeat(36)}00ffffffff`.repeat(4)}${outputs([P2WPKH])}00000000`;
  expect(content(four)).toBe(0);
});

test('tx_classes__transaction_classes__p2pk_off_curve__fake_pubkey', () => {
  expect(content(legacy([`2102${NOT_X}ac`]))).toBe(TxClass.fakePubkey);
  expect(content(legacy([`2102${G}ac`]))).toBe(0);
});

test('tx_classes__transaction_classes__multisig_burn_key__fake_pubkey', () => {
  expect(content(legacy([`512102${G}2102${'22'.repeat(32)}52ae`]))).toBe(TxClass.fakePubkey);
  expect(content(legacy([`512102${G}4104${G}${G_Y}52ae`]))).toBe(0);
});

test('tx_classes__transaction_classes__olga_run__fake_scripthash', () => {
  // A length of 40 bytes in two scripts, the last 22 bytes of the second zero.
  const first = `0020${'0028'}${'ab'.repeat(30)}`;
  const second = `0020${'ab'.repeat(10)}${'00'.repeat(22)}`;
  expect(content(legacy([first, second]))).toBe(TxClass.fakeScripthash);
  expect(content(legacy([first, `0020${'ab'.repeat(32)}`]))).toBe(0);
});

test('tx_classes__transaction_classes__envelope_in_tapscript__inscription', () => {
  const leaf = `20${'33'.repeat(32)}ac0063036f726451${'01'}${'61'}68`;
  expect(content(witnessed([`${'44'.repeat(64)}`, leaf, CONTROL], [P2WPKH]))).toBe(TxClass.inscription);
  expect(content(witnessed([`${'44'.repeat(64)}`, leaf, `c1${'22'.repeat(31)}`], [P2WPKH]))).toBe(0);
});

test('tx_classes__tapscript_leaf__annex__dropped', () => {
  const witness = ['aa', 'bb', CONTROL, '50ff'].map(bytes);
  expect(tapscriptLeaf(witness)).toEqual(bytes('bb'));
});

test('tx_classes__tapscript_leaf__key_path_or_other_leaf__undefined', () => {
  expect(tapscriptLeaf([bytes('44'.repeat(64))])).toBeUndefined();
  expect(tapscriptLeaf(['bb', `c2${'22'.repeat(32)}`].map(bytes))).toBeUndefined();
  expect(tapscriptLeaf(['bb', `c0${'22'.repeat(31)}`].map(bytes))).toBeUndefined();
});

test('tx_classes__script_ops__pushes__data_and_ops', () => {
  const ops = scriptOps(bytes('004c02abcd4d0100ef51ac'));
  expect(ops.map((op) => op.op)).toEqual([0x00, 0x4c, 0x4d, 0x51, 0xac]);
  expect(ops.map((op) => op.data && Array.from(op.data))).toEqual([null, [0xab, 0xcd], [0xef], null, null]);
});

test('tx_classes__script_ops__push_past_end__stops', () => {
  expect(scriptOps(bytes('514c05ab')).length).toBe(1);
});

test('tx_classes__is_point__generator__true', () => {
  expect(isPoint(bytes(`02${G}`))).toBe(true);
  expect(isPoint(bytes(`04${G}${G_Y}`))).toBe(true);
});

test('tx_classes__is_point__off_curve_or_malformed__false', () => {
  expect(isPoint(bytes(`02${NOT_X}`))).toBe(false);
  expect(isPoint(bytes(`04${G}${G_Y.slice(0, -2)}b9`))).toBe(false);
  expect(isPoint(bytes(`05${G}`))).toBe(false);
  expect(isPoint(bytes(G))).toBe(false);
});

test('tx_classes__is_post_quantum_script__ordinary_or_op_return__false', () => {
  expect(isPostQuantumScript(bytes(P2WPKH))).toBe(false);
  expect(isPostQuantumScript(bytes(`6a${'ab'.repeat(2000)}`))).toBe(false);
});

test('tx_classes__transaction_classes__sequences__rbf', () => {
  expect(has(PLAIN_SEGWIT, TxClass.rbf)).toBe(true);
  expect(has(legacy([P2WPKH]), TxClass.noRbf)).toBe(true);
  expect(has(legacy([P2WPKH]), TxClass.rbf)).toBe(false);
});

test('tx_classes__transaction_classes__version__its_class', () => {
  expect(has(legacy([P2WPKH]), TxClass.v2)).toBe(true);
  expect(has(`01${legacy([P2WPKH]).slice(2)}`, TxClass.v1)).toBe(true);
  expect(has(`03${legacy([P2WPKH]).slice(2)}`, TxClass.v3)).toBe(true);
  expect(classes(`04${legacy([P2WPKH]).slice(2)}`) & (TxClass.v1 | TxClass.v2 | TxClass.v3)).toBe(0);
});

test('tx_classes__transaction_classes__output_scripts__address_types', () => {
  expect(addresses(legacy([`76a914${'11'.repeat(20)}88ac`]))).toBe(TxClass.p2pkh);
  expect(addresses(legacy([`a914${'11'.repeat(20)}87`]))).toBe(TxClass.p2sh);
  expect(addresses(legacy([P2WPKH]))).toBe(TxClass.p2wpkh);
  expect(addresses(legacy([`0020${'11'.repeat(32)}`]))).toBe(TxClass.p2wsh);
  expect(addresses(legacy([`5120${'11'.repeat(32)}`]))).toBe(TxClass.p2tr);
  expect(addresses(legacy([`21${KEY}ac`]))).toBe(TxClass.p2pk);
  expect(addresses(legacy([`5121${KEY}51ae`]))).toBe(TxClass.p2ms);
  expect(addresses(legacy(['6a0101']))).toBe(0);
});

test('tx_classes__transaction_classes__mainnet_inputs__address_types', () => {
  expect(addresses(PLAIN_SEGWIT)).toBe(TxClass.p2tr | TxClass.p2wpkh);
  expect(addresses(PLAIN_LEGACY)).toBe(TxClass.p2pkh | TxClass.p2wpkh);
});

test('tx_classes__transaction_classes__witnesses__address_types', () => {
  expect(addresses(witnessed([SIGNATURE, KEY], ['6a']))).toBe(TxClass.p2wpkh);
  expect(addresses(witnessed([SIGNATURE, `21${KEY}ac`], ['6a']))).toBe(TxClass.p2wsh);
  expect(addresses(witnessed(['44'.repeat(64)], ['6a']))).toBe(TxClass.p2tr);
  expect(addresses(witnessed(['44'.repeat(65)], ['6a']))).toBe(TxClass.p2tr);
});

test('tx_classes__transaction_classes__input_scripts__address_types', () => {
  expect(addresses(spending(push(SIGNATURE) + push(KEY))) & ~TxClass.p2wpkh).toBe(TxClass.p2pkh);
  expect(addresses(spending(push(SIGNATURE))) & ~TxClass.p2wpkh).toBe(TxClass.p2pk);
  expect(addresses(spending(`00${push(SIGNATURE)}${push(SIGNATURE)}`)) & ~TxClass.p2wpkh).toBe(TxClass.p2ms);
  expect(addresses(spending(`00${push(SIGNATURE)}${push(`5121${KEY}51ae`)}`)) & ~TxClass.p2wpkh).toBe(TxClass.p2sh);
  expect(addresses(spending(`${push(SIGNATURE)}ac`)) & ~TxClass.p2wpkh).toBe(0);
});

test('tx_classes__transaction_classes__annex_in_taproot_spend__annex', () => {
  expect(content(witnessed(['44'.repeat(64), '50ff'], [P2WPKH]))).toBe(TxClass.annex);
  expect(content(witnessed([SIGNATURE, KEY], [P2WPKH]))).toBe(0);
});

test('tx_classes__transaction_classes__one_input_to_five__batch_payout', () => {
  expect(content(legacy(Array.from({ length: 5 }, () => P2WPKH)))).toBe(TxClass.batchPayout);
  expect(content(legacy(Array.from({ length: 4 }, () => P2WPKH)))).toBe(0);
});

test('tx_classes__tx_class_groups__every_class__once', () => {
  const ids = TX_CLASS_GROUPS.flatMap((group) => group.classes.map((option) => option.id));
  expect([...ids].sort()).toEqual(Object.keys(TxClass).sort());
});
