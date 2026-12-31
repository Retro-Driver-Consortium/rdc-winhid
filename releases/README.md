# releases

Each release has a folder with the exact files of its download.

## 0.1.1.0

[releases/0.1.1.0/](0.1.1.0/) holds the files of the download.

- The download was built from rdc-winhid commit `6ed914b0433abf7d45ba885cded55998d4a41bd3`.
- rdc-platform-drivers is pinned at `67ac733816334798cc39b5dff0cc504ed482b98e`.

New:

- **All supported systems**
  - RDC WinHID Settings has a new window: your devices on the left, a picture and an explanation for each setting.
  - Live pages show the position, the touches and the buttons as you use a touch pad, touch screen, pen, pointing stick, mouse or game pad. For a keyboard only a count is shown.
  - Most settings count at once, without a restart. The window says when one needs a restart or the device plugged in again.
  - Changing the direction of a touch screen asks if it is right. Without an answer the old direction comes back after 15 seconds.
  - A sound when a finger or pen touches a touch screen, if you switch it on.
  - Setup has a new window, lets you choose the folder, and has Repair.
- **Windows 95, 98 and Me**
  - Built-in touch pads now have pointer acceleration, as on NT: a slow finger moves the pointer less, a fast one more. It is on after the update, so the pad feels different. To turn it off, use the touch pad's "Pointer speed" page in RDC WinHID Settings, or set TouchpadAccel to 0.
  - Built-in touch pads also have drag lock and pinch to zoom. Both are off until you switch them on.

Fixed:

- **All supported systems**
  - Setup's Repair puts back a missing Start menu or Program Manager item.
- **Windows 95, 98 and Me**
  - The new Setup can now also remove an older RDC WinHID that serves an I2C touch pad, touch screen or keyboard.
- **Windows NT 3.1 to 4.0**
  - A pointing stick behind a Synaptics touch pad was not recognised, so RDC WinHID Settings did not show its settings.
  - After an installation, Setup's last page no longer calls a driver failed that only waits for the restart.
  - NT 3.5 and 3.51 only: if the power failed right after a removal, two icons came back in the Startup group, and Windows said at each logon that it cannot find their files.
  - If the power failed near the end of the first installation and you chose "Undo it", Setup said that part of the work was left. Only a restart and another run of Setup finished it.
- **Windows 2000 to 7**
  - A pointing stick behind a Synaptics touch pad could be missing from RDC WinHID Settings after Windows started, seen on XP 64-bit.
  - Windows 7 with an SMBus touch pad: `SETUP.EXE /uninstall /yes` refused to remove RDC WinHID.

| Archive | Bytes | SHA-256 |
|---|---:|---|
| `rdc-winhid-0.1.1.0.zip` | 5484404 | `1d9239072ecc08c16fbaa3d079efca1d6ae85c88c0f8d0002ab2e3e713da37ed` |

| Path | Bytes | SHA-256 |
|---|---:|---|
| `95/PLAT.VXD` | 147019 | `fd32fb8159e4dba71363226704e982fc0a03722b1757655b7ca60147977df2af` |
| `95/PLATDEV.INF` | 8958 | `1dc66a047fc8a374629b2ee2f31eac4681946b07d1068058e29adb3a679312ab` |
| `95/RDCHDI.EXE` | 17590 | `72eb285f1ed7884dd4bf717ec32c96ad18909ba78ac5a8c5d6258638520538b9` |
| `95/RDCHID.CPL` | 8192 | `4157379bd36de759d0057e8a5bccbd876b3fe9dc3f994017d4823934edb02e62` |
| `95/RDCHID.VXD` | 394784 | `79833f3b189fa15ebc1c87b94c328c00f4da4627adc437677b29ebdc3f4385b8` |
| `95/RDCHMON.EXE` | 115200 | `0021effa3363cbd856455f5466793693f522b48e1e9a38ed10df337577ffaa36` |
| `95/RDCMOU.DRV` | 5488 | `f4b0523097f81293c6dd5d9008859bf750eb9ce675a82a5530ce8e5b2bb88cc9` |
| `95/RDCMOU.INF` | 4674 | `cc4cea123ff6610c768c35a608f8424ee0cf0bd48f563b8c5ede650f84c10b9d` |
| `95/RDCSMBD.INF` | 4354 | `72ea11af8180df0db86e6b76bfb0775e725ad425b7295b16c97e9f038823d3fd` |
| `95/RDCTOUCH.SYS` | 275680 | `bdfe00b620e76d26259536ec173bb41d2f2510076e253db7d0ed417f940cb586` |
| `95/RDCTOUCW.INF` | 3162 | `b64030796b5ee66dd5ad51072d039ece774027b6a35cbfaadcf9f292aefdd071` |
| `95/RDCUPAD.SYS` | 41696 | `f1b37827a77343ebef2570fd7a6aed17bc81f6e74530d01aec477ffd7092c010` |
| `95/RDCUPAD.VXD` | 4239 | `364b570b2468a79a8fd953d308dd1f9c25aac07ca694eb08d9b1e89043686d8b` |
| `95/RDCUPADW.INF` | 13120 | `57a1178462bcc0e824be05ccd058192385efc840288fbb4b5b8e5f296dcb2048` |
| `95/RDCUTPAD.SYS` | 57632 | `1b7ea2acc005ef7104cdc273025ae1cdaf981817d9fe4d6365b84dccd7da122e` |
| `95/RDCUTPW.INF` | 1802 | `213ed4bcff6007ed016961edef3267ab8c0de7226876e4e93c233cb0c66240b6` |
| `95/RDCWHL.EXE` | 9240 | `1ec7815b8808638f80a70054b9c4f58f727af39c3bb18092af636a9b5bf1beb9` |
| `95/SETUP.EXE` | 628736 | `ba70bff07296f374c504f8de1a40389201eb3255e0b96d81458df73b4329624e` |
| `98-me/PLAT.VXD` | 147019 | `fd32fb8159e4dba71363226704e982fc0a03722b1757655b7ca60147977df2af` |
| `98-me/PLATDEV.INF` | 8958 | `1dc66a047fc8a374629b2ee2f31eac4681946b07d1068058e29adb3a679312ab` |
| `98-me/RDCHDI.EXE` | 17590 | `72eb285f1ed7884dd4bf717ec32c96ad18909ba78ac5a8c5d6258638520538b9` |
| `98-me/RDCHID.CPL` | 8192 | `4157379bd36de759d0057e8a5bccbd876b3fe9dc3f994017d4823934edb02e62` |
| `98-me/RDCHID.VXD` | 394784 | `79833f3b189fa15ebc1c87b94c328c00f4da4627adc437677b29ebdc3f4385b8` |
| `98-me/RDCHMON.EXE` | 115200 | `0021effa3363cbd856455f5466793693f522b48e1e9a38ed10df337577ffaa36` |
| `98-me/RDCMOU.DRV` | 5488 | `f4b0523097f81293c6dd5d9008859bf750eb9ce675a82a5530ce8e5b2bb88cc9` |
| `98-me/RDCMOU.INF` | 4674 | `cc4cea123ff6610c768c35a608f8424ee0cf0bd48f563b8c5ede650f84c10b9d` |
| `98-me/RDCSMBD.INF` | 4354 | `72ea11af8180df0db86e6b76bfb0775e725ad425b7295b16c97e9f038823d3fd` |
| `98-me/RDCTCH9U.INF` | 6521 | `93a3290d345265e5c915e49423ba2d5e0f1c7a3d9c2899f5e4048d5a0cb2e569` |
| `98-me/RDCTCH9X.INF` | 3610 | `8db32fa0241ff86367256ce78c9e6d2a090497fd10ddc4d41e189afab759d7d3` |
| `98-me/RDCTOUCH.SYS` | 275680 | `bdfe00b620e76d26259536ec173bb41d2f2510076e253db7d0ed417f940cb586` |
| `98-me/RDCUPAD.SYS` | 33952 | `61e97ea895d306f81bdfae0bb781248eeae712e3f7aca12b344729ce3b1c8672` |
| `98-me/RDCUPAD9.INF` | 13868 | `45d5354645d64dd9b3b12d9cd72276ca0dc9421c94085290ece9fa153c80dd5f` |
| `98-me/RDCUTAP9.INF` | 3041 | `21bb04c64802506a72896e752fd9586baf7def9ed3d3d9f91210422f353b0a93` |
| `98-me/RDCUTP9X.INF` | 1823 | `2789bc8bad9b9c55f0460c3ea0ca6ed5c450846363d8ef3bfff2a5111910f8ab` |
| `98-me/RDCUTPAD.SYS` | 57632 | `1b7ea2acc005ef7104cdc273025ae1cdaf981817d9fe4d6365b84dccd7da122e` |
| `98-me/RDCWHL.EXE` | 9240 | `1ec7815b8808638f80a70054b9c4f58f727af39c3bb18092af636a9b5bf1beb9` |
| `98-me/SETUP.EXE` | 620544 | `b3e21f1942c799949b950cb47bf315c17cc1f8b3f75c26747c7b916ba661ee22` |
| `LICENSE` | 18431 | `189b1af95d661151e054cea10c91b3d754e4de4d3fecfb074c1fb29476f7167b` |
| `NOTICE.TXT` | 31959 | `8e66da81f3852c80c0ae9c637486abde3af26a6bdccbaea0522cbae8d1824b14` |
| `NOTICEP.TXT` | 3601 | `901336d8bab4da3f4306f7143a2e83c31f9660c9722a3b24672249f7ee88ef8d` |
| `SETTINGS.TXT` | 41440 | `cf8e69fd75d96b4610bbe30c0e1d4f708042a523efecebabc1db8de3822b4103` |
| `SETUP.EXE` | 14336 | `8df22d34d1c57f943ca0e8d843fb6c4beaec86253db59bac5860439c6fdf60a6` |
| `SHA256.TXT` | 12042 | `ff3cf372fa30b39e187745b1e0a6a881b4bd16e4de8fbed11f4f77ef0581217b` |
| `nt-x64/AMD64/RDCTOUCH.SYS` | 205312 | `0140801299e682af4bab0cbf0d377c4d6a3ec0e5f7a9a820279f53220102c1aa` |
| `nt-x64/PLATI2C.INF` | 18912 | `94526b8042b301872d4c457e910c8f51783462ee07cff91d23c989b9a1cf205f` |
| `nt-x64/PLATI2C.SYS` | 162304 | `e636d79533317a61fdf573fbfd7db6c27724da5aeb5273ed9a4066bb11e63206` |
| `nt-x64/RDCH64.EXE` | 436224 | `c2a40aa4c621821f0976e4705561d204ffa72aee48509dcbf72710c8a856bf5a` |
| `nt-x64/RDCHCMD.EXE` | 355840 | `18504480857070dff1720afd6eb5b2d53338e39e756b1c7693470b2a6d7837c1` |
| `nt-x64/RDCHIDI.INF` | 3989 | `3363d2222bf0d10a445413f796a61791755bd2d0ee0df05b22018eeb14677588` |
| `nt-x64/RDCHIDI.SYS` | 165376 | `3ede832aa2d109a8be7a599dcf5f4ca0712131fa62627a845586117581e06717` |
| `nt-x64/RDCHIDK.INF` | 4307 | `85d2376194200e7d7920facca4f41d65e4d41392a0c471c95fb7246f10bb9df7` |
| `nt-x64/RDCHIDM.INF` | 4282 | `d953153069cb27049fa1a9aceb46016a99ba9fa37cd506049d6e0b9ac54b7d51` |
| `nt-x64/RDCHIDU.INF` | 4105 | `0724170593c33624c6276d4163cc30796ba8d197b1b5e7b18a13b3106f9bcbb3` |
| `nt-x64/RDCHMON.EXE` | 240640 | `68e2dbb4bc9fc78842d00df7ee4d5a15f4b8b935bb17c557510ec67a5158c05c` |
| `nt-x64/RDCPS2.INF` | 3724 | `056d1ec7f316b993ea7e638bd82e094eb48cf2fbc9b1670549365cb0da33355b` |
| `nt-x64/RDCPS2.SYS` | 136704 | `dc4cfbfc04379d05b6074df33516d57dc112f7038a196929638de0c553625ce1` |
| `nt-x64/RDCSKBD.INF` | 3553 | `3af37527d34f23801cbd872d959fa1610c3ee7b23cefcfa1afa976b3557c5d17` |
| `nt-x64/RDCSMB.INF` | 10455 | `27e48209a156a3bc0734006beff12305d046373e5688318e3c5254b4a7d6fd7f` |
| `nt-x64/RDCSMB.SYS` | 164864 | `a8e6ff977909f5defc703cb95e016aae0276bed874861ecf29c9f5c06eb9299a` |
| `nt-x64/RDCSMOU.INF` | 3468 | `d35fe77477b00e9d5104fa0e70a5e4a828a8a52825c5bd199b191b638d987747` |
| `nt-x64/RDCTCHU.INF` | 19905 | `8f33f25459acddfa4141029cf322c64ea508a11d818b1eaee633dde2078cad73` |
| `nt-x64/RDCTOUCH.INF` | 5237 | `30b168f281d15934a0b4f37479d6d0c5dbe2a66ee7045fbd04d94c1a619fef39` |
| `nt-x64/RDCUPAD.SYS` | 43008 | `7af410ba432fc57225c334033dd51c9d67c1f5cd51ab61df5ccc76b3dd0346cc` |
| `nt-x64/RDCUPADX.INF` | 27373 | `cef3fd13658b3f11f41c1f244306341b1b2480fda3d8e4f07b6c17411340e79d` |
| `nt-x64/RDCUTAPL.INF` | 5600 | `bc67953e8c1b849783932facf06a206ccc24a3b25f4eda83a36c09ceb45b1dbc` |
| `nt-x64/RDCUTPAD.INF` | 2144 | `fb88b5b914251ed9cebfa0cd4678576abcb664b8d13077ccff60d5e221ee7a1c` |
| `nt-x64/RDCUTPAD.SYS` | 66560 | `9037b36e396dc29a2aebac46bf88a4aab13fe0908784f3a9d53f7aad31f4a22a` |
| `nt-x64/SETUP.EXE` | 356352 | `bfba0e8e22f135b33c4ec91493629b846085f7600ce9c7ef846c4858dec8d295` |
| `nt-x64/plati2c.cat` | 19399 | `0944c4e944866c4b3fc333f3a3959f3a34f5533b487e76c465cf574efeeaae87` |
| `nt-x64/rdchid.cer` | 916 | `abae79b373794bd3fac7547c98ceeffa5ac936b1fbd337011805c1a6537e7bab` |
| `nt-x64/rdchidi.cat` | 4020 | `e59fb163b339b2c4047de644cf5dca004b28072fe1a8294b56c41bb8bb19055e` |
| `nt-x64/rdcps2.cat` | 2889 | `181648c0d67d5ba605630841a2b827204ed5bd8a9808f4d71242bc355fbe5bbe` |
| `nt-x64/rdcsmb.cat` | 9229 | `774db6538675bb90b191a8663ddf97555ae7b80726dddb87fd7f8536d3ee9610` |
| `nt-x64/rdctchu.cat` | 8084 | `319435f072c722687b31ecb381644dbacf2a964584cd7711f794775c56a8976a` |
| `nt-x64/rdctouch.cat` | 3302 | `182481405d3f0bda46405c38ec9db989a2f8791c5384a8e4206803b054457655` |
| `nt-x64/rdcupadx.cat` | 28347 | `d7c8876b4b291f42418992111afb8e1c6a68da3001279462055ad77b467f3815` |
| `nt-x64/rdcutapl.cat` | 5093 | `a6007bdbc76356ca4e9b2cc40be4bc07ba707f28c8c70b2ef4cc281cbce5aa45` |
| `nt-x64/rdcutpad.cat` | 2591 | `2b23e2cf09b17a48d352dae5b5d52fa532c5d7275f3330391a0ad24d7e93ee4e` |
| `nt-x86/PLATI2C.INF` | 18912 | `94526b8042b301872d4c457e910c8f51783462ee07cff91d23c989b9a1cf205f` |
| `nt-x86/PLATI2C.SYS` | 127488 | `c253494a471c74d5cdddeee91168d4e076eda76b8ab587aaf25495fd42ae7cc3` |
| `nt-x86/RDCHCMD.EXE` | 466432 | `362b0c198ac44d94f937f3ab1b80c0082ec70b16a08cf224aebd697d0bacf5a2` |
| `nt-x86/RDCHID.CPL` | 8192 | `4157379bd36de759d0057e8a5bccbd876b3fe9dc3f994017d4823934edb02e62` |
| `nt-x86/RDCHIDI.INF` | 3989 | `3363d2222bf0d10a445413f796a61791755bd2d0ee0df05b22018eeb14677588` |
| `nt-x86/RDCHIDI.SYS` | 129024 | `019571cab630bebb04df9144d1a96c0ab3cb133eca1fe05eb492f4d98d6dc01d` |
| `nt-x86/RDCHIDK.INF` | 4307 | `d7de766faa84262ca823c27101f7e9b8bae787796f5c40e1f68f1090bdb05ad4` |
| `nt-x86/RDCHIDM.INF` | 4282 | `e685228064cab18ca7b88e62f99b8b2511f369e397454d4d0af83cbf764ad3bb` |
| `nt-x86/RDCHIDU.INF` | 4105 | `ab0d6fd251abf36545c48a75ce894f0d01349165d2a3256d6ec25bda72374dc3` |
| `nt-x86/RDCHMON.EXE` | 240640 | `68e2dbb4bc9fc78842d00df7ee4d5a15f4b8b935bb17c557510ec67a5158c05c` |
| `nt-x86/RDCPS2.INF` | 3724 | `056d1ec7f316b993ea7e638bd82e094eb48cf2fbc9b1670549365cb0da33355b` |
| `nt-x86/RDCPS2.SYS` | 110080 | `6d10a10b89b685180825728edeab86738839114f46529f54d1a8524cf3136f68` |
| `nt-x86/RDCSKBD.INF` | 3554 | `1f7bcd5e477bba7508544013c0321e88b11d47178d1ad134b2abb0c7d5b20bf2` |
| `nt-x86/RDCSMB.INF` | 10455 | `27e48209a156a3bc0734006beff12305d046373e5688318e3c5254b4a7d6fd7f` |
| `nt-x86/RDCSMB.SYS` | 128512 | `cc4d9bf84b147d037017eedf723a29ce47db72a03a343c2653a18dc1fc01b17a` |
| `nt-x86/RDCSMOU.INF` | 3469 | `47ae23d0226dd6a82ec998bfca191346ce15c8e11d5bfb90bef5c4a71b0b4767` |
| `nt-x86/RDCTCHU.INF` | 19905 | `8f33f25459acddfa4141029cf322c64ea508a11d818b1eaee633dde2078cad73` |
| `nt-x86/RDCTOUCH.INF` | 5237 | `30b168f281d15934a0b4f37479d6d0c5dbe2a66ee7045fbd04d94c1a619fef39` |
| `nt-x86/RDCTOUCH.SYS` | 160768 | `d7a4cab9fcff76dbf0ba12f9a5cc64b7979f4736960aac74fe3764ca5eec11c3` |
| `nt-x86/RDCUPAD.SYS` | 33952 | `61e97ea895d306f81bdfae0bb781248eeae712e3f7aca12b344729ce3b1c8672` |
| `nt-x86/RDCUPAD2.INF` | 13958 | `c74828df9d1714455707f575a9640e98309dda1d69aee1e66fbf1795608a49ca` |
| `nt-x86/RDCUPADX.INF` | 27361 | `345ae8be5bf1d94259fe51d71fb9d66b0b4b4d20c6bfb65a2cbd1d20a14da56f` |
| `nt-x86/RDCUTAPL.INF` | 5600 | `bc67953e8c1b849783932facf06a206ccc24a3b25f4eda83a36c09ceb45b1dbc` |
| `nt-x86/RDCUTPAD.INF` | 2144 | `fb88b5b914251ed9cebfa0cd4678576abcb664b8d13077ccff60d5e221ee7a1c` |
| `nt-x86/RDCUTPAD.SYS` | 57632 | `1b7ea2acc005ef7104cdc273025ae1cdaf981817d9fe4d6365b84dccd7da122e` |
| `nt-x86/SETUP.EXE` | 466432 | `240b0f4e8c082c4d66d44accd156b61a9cb98667141b75f91e270f9b21531b62` |
| `nt-x86/plati2c.cat` | 19399 | `6d5511c630346211c9721f08eaa5e32610e558a3e551c766ec56bc43cfab7b38` |
| `nt-x86/rdchidi.cat` | 2715 | `400da89b3613c21d194b272772a7b00f285ac2d6b8a8251480b44b90cda7ff87` |
| `nt-x86/rdchidk.cat` | 2715 | `50601498acdc2d378d7128998fb8f697a2d5405b96731b65406e8216fe868953` |
| `nt-x86/rdchidm.cat` | 2715 | `8dd1dedc3a69cd07297697ea60773e57ce98af96ef31fcd4cede0b1d5663bc5e` |
| `nt-x86/rdchidu.cat` | 2585 | `51669cca25e12eb0b7b2024d1285ce772661e7b886a7e1973f5f796e541f61da` |
| `nt-x86/rdcps2.cat` | 2889 | `41be2540106107004e6fbc95376f9e3d72c200bbdd437abcc056625eede5e985` |
| `nt-x86/rdcskbd.cat` | 8409 | `9e7696362cb68378b8eeee79adb2bd983ad6358cdf10e863253e516eff27acde` |
| `nt-x86/rdcsmb.cat` | 8407 | `d0ec0c8abe5961c3483b26c859f453db6dca37f0d0454f1d3d7a4113a8490a2c` |
| `nt-x86/rdcsmou.cat` | 8409 | `5db570b178cc2a6d77e21e0d45dbf4382cf9ad5a562b72f61cb80c323a13c317` |
| `nt-x86/rdctchu.cat` | 8084 | `319435f072c722687b31ecb381644dbacf2a964584cd7711f794775c56a8976a` |
| `nt-x86/rdctouch.cat` | 3302 | `182481405d3f0bda46405c38ec9db989a2f8791c5384a8e4206803b054457655` |
| `nt-x86/rdcupad2.cat` | 28147 | `5c724c138d5c5a9c6754796da77029d377bbe394c2b6b1f4eb1257e140d20cf6` |
| `nt-x86/rdcupadx.cat` | 28347 | `ffd79d0bee02dedfb542da327572a9f1200b0b59215235f5bfb350dd2452b73d` |
| `nt-x86/rdcutapl.cat` | 5131 | `b2967eb7a1b7ac97fd679ca43f2ea97d38d5d2feacedcc9be9e46a7fe20d6659` |
| `nt-x86/rdcutpad.cat` | 2629 | `e6d53a360f4ba7fd276268b73c35ee98304d7c493c436da9b1f24a84586d9e1e` |
| `nt3-4/PLATI2C.SYS` | 198656 | `62850318d64e4b07f704147a0b33476397b4b0ac9af210cb52a8d0e96d08bf84` |
| `nt3-4/RDCHCFN.EXE` | 1039872 | `8eefe6a981c138acedf124033173c8649965b132fadd0caac1b15f069e705239` |
| `nt3-4/RDCHCMD.EXE` | 479744 | `0095b7db980187d26a90f08a344a8bab4979e915572dc2893a68b5857297eb3e` |
| `nt3-4/RDCHID.CPL` | 8192 | `4157379bd36de759d0057e8a5bccbd876b3fe9dc3f994017d4823934edb02e62` |
| `nt3-4/RDCHIDI.INI` | 3747 | `82227cffcfe062965e6c036cc9bb5d172290ef03949f07019de07b02584f0502` |
| `nt3-4/RDCHIDI.REG` | 3036 | `ef3e35b35d974ffe15e31a7a1ec00a574b89253933c751e4dbad3d05bb3dac8c` |
| `nt3-4/RDCHIDI.SYS` | 171520 | `7c00753a43af91ec65653988a36770a6ecc949e5ccf1c10f79fb26f31dec84b1` |
| `nt3-4/RDCHMON.EXE` | 240640 | `68e2dbb4bc9fc78842d00df7ee4d5a15f4b8b935bb17c557510ec67a5158c05c` |
| `nt3-4/RDCPS2.INI` | 2968 | `2e419c9b4f998487b4c878bd6f91aaa0fbccec54a68ef9d2b59124d95d11cb73` |
| `nt3-4/RDCPS2.REG` | 2427 | `44c9a265d40d0628f0c430cbbdd520e9fd28d156636e13307b04e30804169461` |
| `nt3-4/RDCPS2.SYS` | 160768 | `046281d89c0f74527ff361d80405d4cab10510a3f39d9d35bb90c62bed9e67fc` |
| `nt3-4/RDCSMB.INI` | 3107 | `c3ee7853be2a351478ea9469c415b3c3d196f91915e37732951fe746475ff0cd` |
| `nt3-4/RDCSMB.REG` | 2513 | `3aec37384dd38538cb91b264b848864f36bd72ffa2c8be13eba4f07f41ef034e` |
| `nt3-4/RDCSMB.SYS` | 170496 | `3a770a0d17fb0d252425a4e5cbe7a098e6244bf2b0ad257a039fc00585d4f89e` |
| `nt3-4/RDCTOUCH.SYS` | 275680 | `bdfe00b620e76d26259536ec173bb41d2f2510076e253db7d0ed417f940cb586` |
| `nt3-4/RDCTSER.INI` | 2859 | `0881dfe5301e69f8dc7a51116d15e97ebb70be294d601aea0665f19359d7401c` |
| `nt3-4/RDCTSER.REG` | 2326 | `800253599abfa062784fecfb4477437eb1ede30e46f9a04da7b818c80b1d8aa6` |
| `nt3-4/RDCTSER.SYS` | 154624 | `4b73bd981429014faaf8b87bc0897c0008069c3b9d00a6a353dd78c8b80a4cde` |
| `nt3-4/RDCUPAD.SYS` | 41696 | `f1b37827a77343ebef2570fd7a6aed17bc81f6e74530d01aec477ffd7092c010` |
| `nt3-4/RDCUPJOY.DLL` | 6656 | `fce2b25689ca1283a6a6b3aaaacbb8608c38444249d64f8fe24c777dbf8c9c43` |
| `nt3-4/RDCUTPAD.SYS` | 57632 | `1b7ea2acc005ef7104cdc273025ae1cdaf981817d9fe4d6365b84dccd7da122e` |
| `nt3-4/SETUP.EXE` | 480256 | `b11f064473a9c94efe27d5d6cd25fa088a189d85d8236e560844676206f851ce` |
| `readme.txt` | 11254 | `045135e3d25eae5245c8c3e4a4e27f4a17f659019a9ff196addecc649a2256e8` |
| `tools/RDCHCF32.EXE` | 1045504 | `87fc571c84436b2c9be74341a03b604bb8b277f04d244f08fe53154ea058a6a3` |

## 0.1.0.0

[releases/0.1.0.0/](0.1.0.0/) holds the files of the download.

- The download was built from rdc-winhid commit `001f9a5ecb8fb3f747ba94001c05cb7347f99efd`.
- rdc-platform-drivers is pinned at `67ac733816334798cc39b5dff0cc504ed482b98e`.

Fixed:

- Windows 98, 98 SE and Me: if SYSTEM.INI has the line mouse=*vmd, a USB touch screen or USB touch pad could stop Windows with a blue screen or not work at all. Setup now puts Windows' own line back. If you already have WinHID installed, run the new Setup once.

Known limitation:

- Windows NT 3.1 to 4.0: do not switch the PC off while Setup updates RDC WinHID. If the power fails and the keyboard does not work afterwards, wait a minute at the logon screen, then switch off and on once more. If it still does not work, or Windows stops with a blue screen that names rdcps2.sys, start from a DOS disk and copy RDCPS2.SYS from the package's nt3-4 folder to System32\Drivers in the Windows folder (FAT disks only).

| Archive | Bytes | SHA-256 |
|---|---:|---|
| `rdc-winhid-0.1.0.0.zip` | 5002418 | `69635a519fd077539fdd202479d495c6545afa91156086c5cd2ccd7cbdc5b21f` |

| Path | Bytes | SHA-256 |
|---|---:|---|
| `95/PLAT.VXD` | 147019 | `fd32fb8159e4dba71363226704e982fc0a03722b1757655b7ca60147977df2af` |
| `95/PLATDEV.INF` | 8958 | `1dc66a047fc8a374629b2ee2f31eac4681946b07d1068058e29adb3a679312ab` |
| `95/RDCHDI.EXE` | 17514 | `a70f65f8286b6213b7ddf0b8bbed2c97f02b48ea7786a8026438bd035dacba1d` |
| `95/RDCHID.CPL` | 8192 | `01f21ffce121b337270b0f8061d3dfe3545a48b1ccd7d029b5ac8c1825bf8c7c` |
| `95/RDCHID.VXD` | 374044 | `daa72954912417c20efe7ff2b451eb4af5098b330406fd4d5c38854fc9c9aa35` |
| `95/RDCHMON.EXE` | 102400 | `9b52fc44af03be5e0fc9f55f73ad8a49550e1c346540de6d3563c3939178ec32` |
| `95/RDCMOU.DRV` | 5488 | `59b2f810061e402d4fc2936c3d60657987d5e0a8a158cc0baf772369f8a604b1` |
| `95/RDCMOU.INF` | 3594 | `aa903dab1fa06e7070c396637a90c45a5f2b34c0dd04f30d03d023ac85076cdd` |
| `95/RDCSMBD.INF` | 3274 | `8bd9c198c74b81868ab0537814f117ed401512ad10b8c83a76fbc3c2a201b590` |
| `95/RDCTOUCH.SYS` | 263136 | `c33c6dfde073af2ab7995eb2c96946e4363c8a3c5fe3ff56df8fc7acb680df4b` |
| `95/RDCTOUCW.INF` | 3162 | `89aee5409dee72e9b4373f6e28d4d1b6b302aca89cb152dd32039d3752a029ce` |
| `95/RDCUPAD.SYS` | 37760 | `0a6666db6f789b812744911833a31861ebcf626d818a88d402b13a3d8167c6dd` |
| `95/RDCUPAD.VXD` | 4239 | `eccbe71164045d732317e7943a02c4517cac39a9d7d8d28b9410c231888154b0` |
| `95/RDCUPADW.INF` | 13120 | `6552e58d4d156c205854e7b5bcdcf7f9bfe6c54d84eb966da67e5cbb76b6f445` |
| `95/RDCUTPAD.SYS` | 43264 | `acef0b1e54ae0493fd1793d4738c003b7504697983630fbb6b0c667e0f2a6887` |
| `95/RDCUTPW.INF` | 1802 | `b7f5cbc00bbb3fed9ef7ba48c115daaeaae1f2c54ed019bd026c94f67878a2c4` |
| `95/RDCWHL.EXE` | 9240 | `8bf52410b5a3b92553fb24d7d142e6cd42673adce66067f6fc219820df32d975` |
| `95/SETUP.EXE` | 398848 | `01682d139df956f4aa1a62d1af949f1a7ddff8576463698f6cc18527327fd385` |
| `98-me/PLAT.VXD` | 147019 | `fd32fb8159e4dba71363226704e982fc0a03722b1757655b7ca60147977df2af` |
| `98-me/PLATDEV.INF` | 8958 | `1dc66a047fc8a374629b2ee2f31eac4681946b07d1068058e29adb3a679312ab` |
| `98-me/RDCHDI.EXE` | 17514 | `a70f65f8286b6213b7ddf0b8bbed2c97f02b48ea7786a8026438bd035dacba1d` |
| `98-me/RDCHID.CPL` | 8192 | `01f21ffce121b337270b0f8061d3dfe3545a48b1ccd7d029b5ac8c1825bf8c7c` |
| `98-me/RDCHID.VXD` | 374044 | `daa72954912417c20efe7ff2b451eb4af5098b330406fd4d5c38854fc9c9aa35` |
| `98-me/RDCHMON.EXE` | 102400 | `9b52fc44af03be5e0fc9f55f73ad8a49550e1c346540de6d3563c3939178ec32` |
| `98-me/RDCMOU.DRV` | 5488 | `59b2f810061e402d4fc2936c3d60657987d5e0a8a158cc0baf772369f8a604b1` |
| `98-me/RDCMOU.INF` | 3594 | `aa903dab1fa06e7070c396637a90c45a5f2b34c0dd04f30d03d023ac85076cdd` |
| `98-me/RDCSMBD.INF` | 3274 | `8bd9c198c74b81868ab0537814f117ed401512ad10b8c83a76fbc3c2a201b590` |
| `98-me/RDCTCH9U.INF` | 6521 | `dc3e91a1c153a6f265418a372b828204e3c47ee33bf57b7c32914b10b74f8ad4` |
| `98-me/RDCTCH9X.INF` | 3610 | `0f46f65f7e0d43279ace780388c2a081ad6de975ca03cae7c27fd80c9d8d129f` |
| `98-me/RDCTOUCH.SYS` | 263136 | `c33c6dfde073af2ab7995eb2c96946e4363c8a3c5fe3ff56df8fc7acb680df4b` |
| `98-me/RDCUPAD.SYS` | 33952 | `6751c5c1b9ff2332bd404e6adea74e8c241ad966e1c2e28c4f9d5d4712e4eba6` |
| `98-me/RDCUPAD9.INF` | 13868 | `97aea0bee92a06736fb85f0b2b82d44e4db7964af2f86e4f7e1eda0ce1a5060b` |
| `98-me/RDCUTAP9.INF` | 3083 | `ebcd8ed7f8ed49d17a26e7511af7df9dc5c214b6280e49c1a14ffa36d6bad666` |
| `98-me/RDCUTP9X.INF` | 1823 | `d77345f639abc684a15be7db833b2aaa50fd19b91c3f8665b89efd556258e8be` |
| `98-me/RDCUTPAD.SYS` | 43264 | `acef0b1e54ae0493fd1793d4738c003b7504697983630fbb6b0c667e0f2a6887` |
| `98-me/RDCWHL.EXE` | 9240 | `8bf52410b5a3b92553fb24d7d142e6cd42673adce66067f6fc219820df32d975` |
| `98-me/SETUP.EXE` | 389632 | `3a0cb8b6386f314e5672300b4f29db9448098022103d890dd8559f1bde9f968a` |
| `LICENSE` | 18431 | `189b1af95d661151e054cea10c91b3d754e4de4d3fecfb074c1fb29476f7167b` |
| `NOTICE.TXT` | 31959 | `8e66da81f3852c80c0ae9c637486abde3af26a6bdccbaea0522cbae8d1824b14` |
| `NOTICEP.TXT` | 3601 | `901336d8bab4da3f4306f7143a2e83c31f9660c9722a3b24672249f7ee88ef8d` |
| `SETTINGS.TXT` | 37671 | `6e14a8a87966d0b8f3d17ac2646a21f0e66d5e8797affec13448a334294f91e4` |
| `SETUP.EXE` | 12288 | `d8e78a96fe82eab3a9819f7e14af95b5b4f3e8d961ac77a926e1a45564013e20` |
| `SHA256.TXT` | 12042 | `1e6f2b3277f42955c840ae88c33b3a79a2efe9e2d6726c039c30660a60fd6b22` |
| `nt-x64/AMD64/RDCTOUCH.SYS` | 197120 | `a50bca76bb482420623e680c80d5d20e1f1db1b6cd60f77818424648b0b1d569` |
| `nt-x64/PLATI2C.INF` | 18912 | `8dc4931078615e83e74b51c45a84ab083a0e895d6f9117ec55612a6e5c13123f` |
| `nt-x64/PLATI2C.SYS` | 162304 | `4a11bf10461ae89f8b5823212dad059fb780ae66e838e5bce408a16abbed90fe` |
| `nt-x64/RDCH64.EXE` | 342528 | `1c992d333eb714274ae772dba168e667f29bce4ae030683cea7da25cd949a279` |
| `nt-x64/RDCHCMD.EXE` | 286208 | `ce6f0496da8c71e78f6f0a2f813130aebbfa245c8cfd927c86c9a3f445f11f0b` |
| `nt-x64/RDCHIDI.INF` | 3989 | `6246949ed7939f13b9a9114a2d40868443394a1cdae71fbea3a6f9e5587e5992` |
| `nt-x64/RDCHIDI.SYS` | 151552 | `ed1c08deb22314184eaf1b581598e30f2822e1c49620d346197d0b9bb1ddeffb` |
| `nt-x64/RDCHIDK.INF` | 4307 | `1329cd2c9b3425db81a0b5b7419bb70d819575250ddf89e105fd7d14c7845504` |
| `nt-x64/RDCHIDM.INF` | 4282 | `e5f5a92253bb875495bae0c4817bbbcdb96f3e306ba37494fe913786fbac2e38` |
| `nt-x64/RDCHIDU.INF` | 4113 | `3954ef9ac8632d205a502539ed33868efc9bfb008f8f90603ddd6468957fdffc` |
| `nt-x64/RDCHMON.EXE` | 231936 | `c50150ab45934b88f2aefe74f5758df2df3ec78efcdfb6b7b1f8450a58570913` |
| `nt-x64/RDCPS2.INF` | 3724 | `4db65f6fdf5302bff59cd6af270c978bf11dbb81f9aa5f72f6ad312db8e2d8fa` |
| `nt-x64/RDCPS2.SYS` | 124928 | `43943d2af3c84edf615398e566d0567f3b66fd1020f182151a9694a483127d96` |
| `nt-x64/RDCSKBD.INF` | 3553 | `4a124257b8c081f5c90953467dbcdaea70a88a9a419571e91903bcf9634a39f5` |
| `nt-x64/RDCSMB.INF` | 10455 | `04f67f945453a7012a9c6ae21e82dfb6777338725882d817982a336aad77b5f0` |
| `nt-x64/RDCSMB.SYS` | 154112 | `30e0c4885d0eb250e25f8a2de9dce71515772bb73d70197141a95d587e273c11` |
| `nt-x64/RDCSMOU.INF` | 3468 | `58b1ad9efdabc3be4624693a0c377dfc491122765d494b2359355dc56d1f2939` |
| `nt-x64/RDCTCHU.INF` | 19905 | `71f95f77bf7753bc99ddda8901c825dc5ebe49348f7ef758a4d9fc9ffd5e7940` |
| `nt-x64/RDCTOUCH.INF` | 5237 | `de11e1f985efc236804733816fd990fda9b37f46f22c703ed145be2ead8e380a` |
| `nt-x64/RDCUPAD.SYS` | 43008 | `94bcb1abff0329ff94a2ccdf380b0324f64fb7bff79ca14df46298ece2e32931` |
| `nt-x64/RDCUPADX.INF` | 27373 | `c0c7483cbd9cd9444d007b27692ace212d8e972b972411e13bfa8ba7ba1d65a2` |
| `nt-x64/RDCUTAPL.INF` | 5642 | `a6265a30a58c3bbf4d4682069d2e3606281773fbff157c9d772a6c6c8d4c3cbc` |
| `nt-x64/RDCUTPAD.INF` | 2144 | `b8d1df8fc1b60038fabefd6f23de51399c8ee711a74c826fe09c85ade157f824` |
| `nt-x64/RDCUTPAD.SYS` | 56832 | `3146e6645e3b3c21be93afb1a4ee11e9f263cf3cecaed4a21acc8090b39bd4e5` |
| `nt-x64/SETUP.EXE` | 286720 | `20de3ed9b9f020c40d7d4a35c51d1213812de56c9c11803231a96bd7dc7e57fb` |
| `nt-x64/plati2c.cat` | 19399 | `e6c47c1c1b9208df001e65e7005b8dfb85cc85a44705d8d65c41ed956a8af509` |
| `nt-x64/rdchid.cer` | 916 | `abae79b373794bd3fac7547c98ceeffa5ac936b1fbd337011805c1a6537e7bab` |
| `nt-x64/rdchidi.cat` | 4020 | `cdaa110ea61e575228b2f8050cd87c6b039563770004e37e7d272ca871384458` |
| `nt-x64/rdcps2.cat` | 2889 | `d3b7871f09b01b0fffaa16d7b74a1da833d08e666dccc5fdc0bedf37e4c72774` |
| `nt-x64/rdcsmb.cat` | 9229 | `8b507c3e239e6e1deebaa282e95cf9ba25125861d7275fda91e3fa9419c39149` |
| `nt-x64/rdctchu.cat` | 8084 | `8dbda13b9087f09ea63be7b5fc4602a2583d06ea4bae60fc1c5165c668247f72` |
| `nt-x64/rdctouch.cat` | 3302 | `419238e610543c71d364d3031938de1d0a43d0f2f4089ca40bdbf78456bfeee4` |
| `nt-x64/rdcupadx.cat` | 28347 | `8b111e435279546651156ae2f1b111209014de2af0f6188c4623cf2429740c32` |
| `nt-x64/rdcutapl.cat` | 5093 | `a13620e43b5dc1495df4edb71a3e690019708f8e6bf52d131e5eac1107ba8349` |
| `nt-x64/rdcutpad.cat` | 2591 | `931ec09170accb61a8d1156ae142bc05d905fcba8041382c848f0dc9296f858e` |
| `nt-x86/PLATI2C.INF` | 18912 | `8dc4931078615e83e74b51c45a84ab083a0e895d6f9117ec55612a6e5c13123f` |
| `nt-x86/PLATI2C.SYS` | 127488 | `cfaba0b5eb28d77fe587b97be181da719310fa6f169778d90c5efe43ffaa905b` |
| `nt-x86/RDCHCMD.EXE` | 391680 | `30178f9beb983c19c5cead4da65f89d08eef50d7f3931ee5c757cca7369385e8` |
| `nt-x86/RDCHID.CPL` | 8192 | `01f21ffce121b337270b0f8061d3dfe3545a48b1ccd7d029b5ac8c1825bf8c7c` |
| `nt-x86/RDCHIDI.INF` | 3989 | `6246949ed7939f13b9a9114a2d40868443394a1cdae71fbea3a6f9e5587e5992` |
| `nt-x86/RDCHIDI.SYS` | 118784 | `5db9b3ea71dfbed93ef3d0dfdca308c3fef520ec23418dd860207cc8891d86cd` |
| `nt-x86/RDCHIDK.INF` | 4307 | `8e5c697a6dbf0071c108b4ab719629987258626cbb906672b0610df317350591` |
| `nt-x86/RDCHIDM.INF` | 4282 | `b6dca2433d1c617f1ec532d7303620a4bba27efa38f08e42983abfa5d981995e` |
| `nt-x86/RDCHIDU.INF` | 4113 | `10da2032a24295b66fb3f7aed3e5b9dda2dfb8b86886ac1b680c7c1c355d7036` |
| `nt-x86/RDCHMON.EXE` | 231936 | `c50150ab45934b88f2aefe74f5758df2df3ec78efcdfb6b7b1f8450a58570913` |
| `nt-x86/RDCPS2.INF` | 3724 | `4db65f6fdf5302bff59cd6af270c978bf11dbb81f9aa5f72f6ad312db8e2d8fa` |
| `nt-x86/RDCPS2.SYS` | 100864 | `33257a462107ef1d1b4f7b59ed76691aa01ed7f1b185c85b4d591e9672c37cc1` |
| `nt-x86/RDCSKBD.INF` | 3554 | `be4d048e8ab0182b5795a6f919c2ac4c5419b489d8ac88d052587e9baadbdf12` |
| `nt-x86/RDCSMB.INF` | 10455 | `04f67f945453a7012a9c6ae21e82dfb6777338725882d817982a336aad77b5f0` |
| `nt-x86/RDCSMB.SYS` | 120320 | `ca13da50f7239135a7b43caa6f301d9bf49364d362a0bd8a56f1c45d4d4d3858` |
| `nt-x86/RDCSMOU.INF` | 3469 | `78fb20a1994d75b1d7d6e45990c05e762b5862aa55d22b9989ee09b225ab19c0` |
| `nt-x86/RDCTCHU.INF` | 19905 | `71f95f77bf7753bc99ddda8901c825dc5ebe49348f7ef758a4d9fc9ffd5e7940` |
| `nt-x86/RDCTOUCH.INF` | 5237 | `de11e1f985efc236804733816fd990fda9b37f46f22c703ed145be2ead8e380a` |
| `nt-x86/RDCTOUCH.SYS` | 154624 | `c97860b1ef8f1421f7bd2a43ead454e8ba9716542f4d41b96ee181791266cf0d` |
| `nt-x86/RDCUPAD.SYS` | 33952 | `6751c5c1b9ff2332bd404e6adea74e8c241ad966e1c2e28c4f9d5d4712e4eba6` |
| `nt-x86/RDCUPAD2.INF` | 13958 | `34ac287d6c75dcaf8b85c9d561f27703018012e75ffee3d54416d9ff8012c7fa` |
| `nt-x86/RDCUPADX.INF` | 27361 | `25d3f2eebc92b245d7aba63d17d3e65660f332fc5045866a49b579b67c58bda2` |
| `nt-x86/RDCUTAPL.INF` | 5642 | `a6265a30a58c3bbf4d4682069d2e3606281773fbff157c9d772a6c6c8d4c3cbc` |
| `nt-x86/RDCUTPAD.INF` | 2144 | `b8d1df8fc1b60038fabefd6f23de51399c8ee711a74c826fe09c85ade157f824` |
| `nt-x86/RDCUTPAD.SYS` | 43264 | `acef0b1e54ae0493fd1793d4738c003b7504697983630fbb6b0c667e0f2a6887` |
| `nt-x86/SETUP.EXE` | 391680 | `97a820785cb184fbb201a93ab2fc62fba9a97fcba47e326e9b824d48e637409b` |
| `nt-x86/plati2c.cat` | 19399 | `05aeb1f65a8641c8ab3df615f7399bb7d99a251e21d0c0343cc40e81d4fc38f2` |
| `nt-x86/rdchidi.cat` | 2715 | `d11ad05c8d7e292a23ee090714b1ad7d84ae6e60ade4f017400440af894e5412` |
| `nt-x86/rdchidk.cat` | 2715 | `eb1c8f8b4f9d3d0ee760b99bdc8e87f658a6c74c14d7b4a916121707796f89fa` |
| `nt-x86/rdchidm.cat` | 2715 | `fa5757aa1b904373c77fd14721e395d529af5f300ca7d96cfa0885df60e41b04` |
| `nt-x86/rdchidu.cat` | 2585 | `cecb6a71f87ba1a307b39cbf8a185888bdd2fd4e938e1eb88c0d7528d0a2a89f` |
| `nt-x86/rdcps2.cat` | 2889 | `cf016fc1b22c6c53da9e18d2f127d674017f9a4d626b6391d68a34575d8bc639` |
| `nt-x86/rdcskbd.cat` | 8409 | `0c0ac064d78983d9f80dcbb3891c34c34ca481455e25fe2a256a3b6e1463495b` |
| `nt-x86/rdcsmb.cat` | 8407 | `29094a354aac563fc2257c40b097b3f8cbd9f470050dc1819681e308136874c8` |
| `nt-x86/rdcsmou.cat` | 8409 | `f3f0813e20917013a3944c9941a7073e234bdd66b51cb6a7bf98e06ec5e60210` |
| `nt-x86/rdctchu.cat` | 8084 | `8dbda13b9087f09ea63be7b5fc4602a2583d06ea4bae60fc1c5165c668247f72` |
| `nt-x86/rdctouch.cat` | 3302 | `419238e610543c71d364d3031938de1d0a43d0f2f4089ca40bdbf78456bfeee4` |
| `nt-x86/rdcupad2.cat` | 28147 | `d8fded2dbf53be7b8a3240e5258047f5dcb0c493d8aad4121be62e5e8d703d88` |
| `nt-x86/rdcupadx.cat` | 28347 | `c40206e655440f1f0f335bda41e49e2af39d4758f4280934b636536d3cfab8a1` |
| `nt-x86/rdcutapl.cat` | 5131 | `9d56ce1f216fd2b0180cf3095e3c233c49cb9fe2aa45e3315b5cd6f61313f527` |
| `nt-x86/rdcutpad.cat` | 2629 | `9c510b53f01d792ce8a2ef6516fe0508ce91b4d688b234b76a60fb6a9cc866cc` |
| `nt3-4/PLATI2C.SYS` | 198656 | `78639013943ed7ea35cf0fc2977d204ff14e7bc20798f6bfb944b6ed052dc0a4` |
| `nt3-4/RDCHCFN.EXE` | 548352 | `d74d16d80194f89844cca02d85d312da19141486c49bbd6fb8bca6c888e0d8c5` |
| `nt3-4/RDCHCMD.EXE` | 405504 | `fe1cbd3d1d60a179d9fa4d53b6582c1b4cc0f3429cb664324a94da3fa9007bcc` |
| `nt3-4/RDCHID.CPL` | 8192 | `01f21ffce121b337270b0f8061d3dfe3545a48b1ccd7d029b5ac8c1825bf8c7c` |
| `nt3-4/RDCHIDI.INI` | 3747 | `82227cffcfe062965e6c036cc9bb5d172290ef03949f07019de07b02584f0502` |
| `nt3-4/RDCHIDI.REG` | 3036 | `ef3e35b35d974ffe15e31a7a1ec00a574b89253933c751e4dbad3d05bb3dac8c` |
| `nt3-4/RDCHIDI.SYS` | 150528 | `61efb7ef2a69bbf72751f50f6fe2c0eac4fafa9a23fbbaac71e86096cf20978d` |
| `nt3-4/RDCHMON.EXE` | 231936 | `c50150ab45934b88f2aefe74f5758df2df3ec78efcdfb6b7b1f8450a58570913` |
| `nt3-4/RDCPS2.INI` | 2968 | `2e419c9b4f998487b4c878bd6f91aaa0fbccec54a68ef9d2b59124d95d11cb73` |
| `nt3-4/RDCPS2.REG` | 2427 | `44c9a265d40d0628f0c430cbbdd520e9fd28d156636e13307b04e30804169461` |
| `nt3-4/RDCPS2.SYS` | 141824 | `caf56a2b23010ecb72e75a46d432aeea01024c64a2a3b658fe5708ce0774aa2d` |
| `nt3-4/RDCSMB.INI` | 3107 | `c3ee7853be2a351478ea9469c415b3c3d196f91915e37732951fe746475ff0cd` |
| `nt3-4/RDCSMB.REG` | 2513 | `3aec37384dd38538cb91b264b848864f36bd72ffa2c8be13eba4f07f41ef034e` |
| `nt3-4/RDCSMB.SYS` | 151552 | `154f5cbc812386092d957c79011ccd309b8d21ab81b7ed8fdefcb2351143a015` |
| `nt3-4/RDCTOUCH.SYS` | 263136 | `c33c6dfde073af2ab7995eb2c96946e4363c8a3c5fe3ff56df8fc7acb680df4b` |
| `nt3-4/RDCTSER.INI` | 2859 | `0881dfe5301e69f8dc7a51116d15e97ebb70be294d601aea0665f19359d7401c` |
| `nt3-4/RDCTSER.REG` | 2326 | `800253599abfa062784fecfb4477437eb1ede30e46f9a04da7b818c80b1d8aa6` |
| `nt3-4/RDCTSER.SYS` | 135680 | `f0d29eb04ce4a76cac807fd8638653618cbb14d77748e118fa74324ea967cc09` |
| `nt3-4/RDCUPAD.SYS` | 37760 | `0a6666db6f789b812744911833a31861ebcf626d818a88d402b13a3d8167c6dd` |
| `nt3-4/RDCUPJOY.DLL` | 6656 | `8ca81ea8a894e03118c33d61f9dedeb6e7f84ac0ae652b58eb49480eb81335ce` |
| `nt3-4/RDCUTPAD.SYS` | 43264 | `acef0b1e54ae0493fd1793d4738c003b7504697983630fbb6b0c667e0f2a6887` |
| `nt3-4/SETUP.EXE` | 405504 | `89dcf8cec24c42f1f08eb5996bf35ded144dcc221809153c559ca35fe9c19b78` |
| `readme.txt` | 11210 | `a3c5ba21b83e9512987d54e483660b86ca52551ad71e79c6f7c38d2a4f057157` |
| `tools/RDCHCF32.EXE` | 552960 | `83f43c4a201b9f2fdd54522a6eebb4277b52d2d8649a0fc861197cc773c30c60` |

## 0.0.1.0

[releases/0.0.1.0/](0.0.1.0/) holds the files of the download.

- Release source (rdc-winhid) is commit `62f076092cdc4d46b8488a1043624fede5c465dc`.
- rdc-platform-drivers is pinned at `c45a0bf7f4bfc95183f036f5961b87c7985ad7c2`.

| Archive | Bytes | SHA-256 |
|---|---:|---|
| `rdc-winhid-0.0.1.0.zip` | 4890375 | `7815bf0ca0e964fa89da3c196ed9aef5623601f6051bf86abf23112fc933a7ed` |

| Path | Bytes | SHA-256 |
|---|---:|---|
| `95/PLAT.VXD` | 147019 | `669aa10f8d8eebf1c38d091950b0b994e05a08ebca86ef64dace114e653aba9e` |
| `95/PLATDEV.INF` | 8958 | `1dc66a047fc8a374629b2ee2f31eac4681946b07d1068058e29adb3a679312ab` |
| `95/RDCHDI.EXE` | 17514 | `c09dd19da99d6960cebcfefd05745391c465f0e93293b28eb8aca39a4e631a60` |
| `95/RDCHID.CPL` | 8192 | `7f2441dbb6622ede62b8d65ac2e3e63b92379d8401d10b328fcac1a7fe0f292f` |
| `95/RDCHID.VXD` | 364164 | `fb0acb3bd294452ad7a479366d085b3e2c69438f0125d76a008074798df91f99` |
| `95/RDCHMON.EXE` | 102400 | `5f2b332cf48229cf8571a39964dcd300dce6e860dd39c6514a0e965d8cc4175e` |
| `95/RDCMOU.DRV` | 5488 | `c5c6c900e978bfda278db385c360f7cc6a935509bb167717b2b72823d90dff6f` |
| `95/RDCMOU.INF` | 3594 | `aa903dab1fa06e7070c396637a90c45a5f2b34c0dd04f30d03d023ac85076cdd` |
| `95/RDCSMBD.INF` | 3274 | `8bd9c198c74b81868ab0537814f117ed401512ad10b8c83a76fbc3c2a201b590` |
| `95/RDCTOUCH.SYS` | 263136 | `14900e343220c0feb6eedd622ca34933e23029704515efd91f7a4f774f61b6f9` |
| `95/RDCTOUCW.INF` | 3162 | `065d3b6ce343550ec6e5560bf1b50d49ca703092449c6cd60e63ef0759c4726b` |
| `95/RDCUPAD.SYS` | 37728 | `401454599de8b8af26f5964fb203ace7fb7503bf1a6b07ada55ba9b35980fcf1` |
| `95/RDCUPAD.VXD` | 2063 | `944604501f4c108ace02897f385faae0e98d75d00f98948c015e4cb59903057e` |
| `95/RDCUPADW.INF` | 13120 | `f4d97e43abe738f0348c52742008215515fe5a3d1dc9809110218f963ea5383c` |
| `95/RDCUTPAD.SYS` | 43200 | `40719b042005a1fe90d1da984e8343a702d1a536c11bf65cc05c38900e9df3c3` |
| `95/RDCUTPW.INF` | 1802 | `e967f5bc22e503a06fe6f0ed30a386cbdf8c79b3a8ad40d8f805b10f0c6b8260` |
| `95/RDCWHL.EXE` | 9240 | `e9b780d3bd45b6142390869d0ed18ee088866a839c1204704fa39fcf81ecc3ec` |
| `95/SETUP.EXE` | 377344 | `855192ec0565f4418e06640eb57aacc3ab1b6830a13fe6e5cbbaeb5b16d8af76` |
| `98-me/PLAT.VXD` | 147019 | `669aa10f8d8eebf1c38d091950b0b994e05a08ebca86ef64dace114e653aba9e` |
| `98-me/PLATDEV.INF` | 8958 | `1dc66a047fc8a374629b2ee2f31eac4681946b07d1068058e29adb3a679312ab` |
| `98-me/RDCHDI.EXE` | 17514 | `c09dd19da99d6960cebcfefd05745391c465f0e93293b28eb8aca39a4e631a60` |
| `98-me/RDCHID.CPL` | 8192 | `7f2441dbb6622ede62b8d65ac2e3e63b92379d8401d10b328fcac1a7fe0f292f` |
| `98-me/RDCHID.VXD` | 364164 | `fb0acb3bd294452ad7a479366d085b3e2c69438f0125d76a008074798df91f99` |
| `98-me/RDCHMON.EXE` | 102400 | `5f2b332cf48229cf8571a39964dcd300dce6e860dd39c6514a0e965d8cc4175e` |
| `98-me/RDCMOU.DRV` | 5488 | `c5c6c900e978bfda278db385c360f7cc6a935509bb167717b2b72823d90dff6f` |
| `98-me/RDCMOU.INF` | 3594 | `aa903dab1fa06e7070c396637a90c45a5f2b34c0dd04f30d03d023ac85076cdd` |
| `98-me/RDCSMBD.INF` | 3274 | `8bd9c198c74b81868ab0537814f117ed401512ad10b8c83a76fbc3c2a201b590` |
| `98-me/RDCTCH9U.INF` | 6521 | `bd4e6bf01548293f2d5febf0f49703377964d94dbbc1822cbe8fa83415efe059` |
| `98-me/RDCTCH9X.INF` | 3610 | `267fb5088ab44170147952e5b8f4052d108c07b1b1e01ad2af03e253719b897d` |
| `98-me/RDCTOUCH.SYS` | 263136 | `14900e343220c0feb6eedd622ca34933e23029704515efd91f7a4f774f61b6f9` |
| `98-me/RDCUPAD.SYS` | 33952 | `fa574a513a2eb91fc7533be6712cd1a853a5064ef995693c0043303cec46e7e3` |
| `98-me/RDCUPAD9.INF` | 13868 | `9e0b069aaafb1e027da08deb88f03ed6eb00cf0c47adef3bb024a9ac5b9b22d6` |
| `98-me/RDCUTAP9.INF` | 3083 | `ce9b31308f5318343a8a5e2b356f80857dc996820da27027ced426f81e284678` |
| `98-me/RDCUTP9X.INF` | 1823 | `8a3186995c652a3edae25cd00c28256cdc45be4cf2055a9edf83c3b0a14a50ad` |
| `98-me/RDCUTPAD.SYS` | 43200 | `40719b042005a1fe90d1da984e8343a702d1a536c11bf65cc05c38900e9df3c3` |
| `98-me/RDCWHL.EXE` | 9240 | `e9b780d3bd45b6142390869d0ed18ee088866a839c1204704fa39fcf81ecc3ec` |
| `98-me/SETUP.EXE` | 368640 | `feb7b963f45d99bb9670fdaa0c6863cf36e6a69f2932ce8d61f5328524b8c923` |
| `LICENSE` | 18431 | `189b1af95d661151e054cea10c91b3d754e4de4d3fecfb074c1fb29476f7167b` |
| `NOTICE.TXT` | 31645 | `4fc52c7feb7516ba81cad82d2c4b3eab5f29b6cefa7207f716962a76a8835e84` |
| `NOTICEP.TXT` | 3601 | `901336d8bab4da3f4306f7143a2e83c31f9660c9722a3b24672249f7ee88ef8d` |
| `SETTINGS.TXT` | 37224 | `1009ad4609a3e1615e1991aa5512671ba759a5de4dad5a9d75c4aa5a96c0e5d6` |
| `SETUP.EXE` | 9216 | `35bbc2b5357ca5daee0e02aec46ef1449bdeb6ca921fbe1a5b77dc60de66617b` |
| `SHA256.TXT` | 12042 | `f521417583e35a19bd82984233fabb8f9bd5a3f8b20731924d7770b0890bc9c2` |
| `nt-x64/AMD64/RDCTOUCH.SYS` | 197120 | `6df263bb80057ac6a97a58dd6c0815c99045b2dfb236c07f0548a71d845bc3e3` |
| `nt-x64/PLATI2C.INF` | 18912 | `c1911abeb111beb318133dffde08caccaa89c7947b22da12b7312d2bd859341a` |
| `nt-x64/PLATI2C.SYS` | 162304 | `96ce6910f330f0c5a487fe8370ddb2918fcb0bb1715cc8809f9b0d57dc400612` |
| `nt-x64/RDCH64.EXE` | 317952 | `fffe7d1fe591eb9eafda4904660777a46ae38a6e06818c201925680961160bb1` |
| `nt-x64/RDCHCMD.EXE` | 284672 | `1acbfb4b4ec36c889f8c9cd092e8894b80f4d2200e831772f255787825f0138b` |
| `nt-x64/RDCHIDI.INF` | 3989 | `1657dbbfe2552c1293cc66cbc5d6f2b55d289d548ae3bf3e9d45eb7526694539` |
| `nt-x64/RDCHIDI.SYS` | 151552 | `766d3040459d95be1458eac9dd8ceeb68ab20777820d1606dd421958ca0e7c74` |
| `nt-x64/RDCHIDK.INF` | 4307 | `72be2cdd57d3e6699b2767c52415a468e065d2b9dbc5354d6e6b4fb0f8f561be` |
| `nt-x64/RDCHIDM.INF` | 4282 | `3516f45e156d5caabf1e46da7f879bca4935c598fc8033aca4327b24fffb8aa8` |
| `nt-x64/RDCHIDU.INF` | 4113 | `47c050e80435b610517abdf81e6541b7734e192d1e70f9a4eb383ae883045fbf` |
| `nt-x64/RDCHMON.EXE` | 231424 | `f0bc255ac52bf44ace26f51fd732ba560d98d12c426f9be8db05b6a92c9b21df` |
| `nt-x64/RDCPS2.INF` | 3724 | `893e2cc98a1a899d4827d0c012e8d92ebd552245bdb46fa39169b769ed7477a6` |
| `nt-x64/RDCPS2.SYS` | 124928 | `83655cfcedbac1e798445de88cdcd117b8f73b13b874addd809e136d44a19f1b` |
| `nt-x64/RDCSKBD.INF` | 3508 | `531e24f40acff3be8da4c8154dc245bd51dde2204e01db04d8778d7db26758b4` |
| `nt-x64/RDCSMB.INF` | 10410 | `d9ab99cb01289a9be84d00fb5fa6d581adc746f747422a47fd72ecf547aa5ce8` |
| `nt-x64/RDCSMB.SYS` | 147456 | `a2c16d19c7dcc27782bb999c7fd442ce1415987faadd6ccef0956a98b1c156b5` |
| `nt-x64/RDCSMOU.INF` | 3423 | `806fa47ab5b4cfe2af36d4aeff53f626d1e04ab5d45d9614d83c2b77d5eacd0f` |
| `nt-x64/RDCTCHU.INF` | 19905 | `eef8c7a58158479223373e082d74a3ac2c299b927bd5dba923d9773a49b9ad11` |
| `nt-x64/RDCTOUCH.INF` | 5237 | `dec662436c016566adce1c42bfb03b3acb52057c189f5c1ff1645d3bd35472a2` |
| `nt-x64/RDCUPAD.SYS` | 43008 | `fac899a8228f101750703ccc48f792fd182932b42f95e68e34dc86f3e609deb3` |
| `nt-x64/RDCUPADX.INF` | 7386 | `e14aec24d4e5ba438978d0e59b1f078c26a6e3e3cdc3c00b3608b57d829e7050` |
| `nt-x64/RDCUTAPL.INF` | 5642 | `cf68ffc6bcfe5782c13cff53983e8259425a430997ec8a0ce2d1f43d55a4bbd5` |
| `nt-x64/RDCUTPAD.INF` | 2144 | `31d6b6a8655f12daf84c82a215b7a97d035a3e88975a7cbc61750073d166c6db` |
| `nt-x64/RDCUTPAD.SYS` | 56320 | `a713e0c81d5ce636dc671b0aa0ebf2566f5d7455db0859791200ab672b2e5ea2` |
| `nt-x64/SETUP.EXE` | 284672 | `77997dc24f7750b3601f84043b129df17ef3fc76ce24016caedd26d3c8561610` |
| `nt-x64/plati2c.cat` | 19399 | `7697dfa6fe40f30aca15447d25f012d58b50277768e052ad2953502fe8b40a4c` |
| `nt-x64/rdchid.cer` | 916 | `abae79b373794bd3fac7547c98ceeffa5ac936b1fbd337011805c1a6537e7bab` |
| `nt-x64/rdchidi.cat` | 4020 | `5e30113b524eb957c92e51cf9e3a2c846b71b8c0041f2130e9fe7ef7c1d194bd` |
| `nt-x64/rdcps2.cat` | 2889 | `ca8052dce8636c38b8915721db70d6944a5f7530a83ae94880424eafb73442e7` |
| `nt-x64/rdcsmb.cat` | 9229 | `84424bce497467a920f3f6b521d5e496d47c8cc89e23d50660983534d654b211` |
| `nt-x64/rdctchu.cat` | 8084 | `6d7267ea5fed36539fcd3576b2d676d303bcbf334c40320f63adf019cf405f86` |
| `nt-x64/rdctouch.cat` | 3302 | `2f4c0e8dc83c726dabc112c8445742f45418c8a682bba3189eef0fae9c4a8a65` |
| `nt-x64/rdcupadx.cat` | 14513 | `90f40ccebfca66adc0ec7007b13dd83c587825829c92da051385d82d9cd7a4db` |
| `nt-x64/rdcutapl.cat` | 5093 | `070501c3073ef1df998b722bc67730d3b69294a0bde31ad7137895fbcfd9b61b` |
| `nt-x64/rdcutpad.cat` | 2591 | `6de45af8ea4eb05acb4d65d0dddd87cda61018b273c1431da1a9aa14d80b5b6d` |
| `nt-x86/PLATI2C.INF` | 18912 | `c1911abeb111beb318133dffde08caccaa89c7947b22da12b7312d2bd859341a` |
| `nt-x86/PLATI2C.SYS` | 127488 | `b8fbbfbad36ee75c5af2e2e802c8f43f88ad9437b9e5692ebb36cec1f0a86a40` |
| `nt-x86/RDCHCMD.EXE` | 372736 | `86c011e375ab35707d44c54140eaf63bf9d2f83cb8c415ae0916f2b6469221e1` |
| `nt-x86/RDCHID.CPL` | 8192 | `7f2441dbb6622ede62b8d65ac2e3e63b92379d8401d10b328fcac1a7fe0f292f` |
| `nt-x86/RDCHIDI.INF` | 3989 | `1657dbbfe2552c1293cc66cbc5d6f2b55d289d548ae3bf3e9d45eb7526694539` |
| `nt-x86/RDCHIDI.SYS` | 118784 | `4b280817f0ad258bf36e30b7e86ec771781794f4f99b99cb5f9c88c9d5a91025` |
| `nt-x86/RDCHIDK.INF` | 4307 | `a00e12c2d42a0afad9e252a85ed886d5cdc4dab667b2ce0f06346fc25ae3683b` |
| `nt-x86/RDCHIDM.INF` | 4282 | `d9934ab2d268afac2ff34cc21c1ed212bc2aeadaf99ac401475d4a2004c9b2ee` |
| `nt-x86/RDCHIDU.INF` | 4113 | `c81dadd568799506ff2eec4787c5e4106e246fca9818b4aebd575e901f3797db` |
| `nt-x86/RDCHMON.EXE` | 231424 | `f0bc255ac52bf44ace26f51fd732ba560d98d12c426f9be8db05b6a92c9b21df` |
| `nt-x86/RDCPS2.INF` | 3724 | `893e2cc98a1a899d4827d0c012e8d92ebd552245bdb46fa39169b769ed7477a6` |
| `nt-x86/RDCPS2.SYS` | 100864 | `42ccb4c7dfdb2c8de70ab03dd8440c9e6047952e82162f13c1489ff7f4d3db9e` |
| `nt-x86/RDCSKBD.INF` | 3509 | `4851d7a21880bc93bc0455de5646af127eb872de71c833356dcdb9e9b4f6768d` |
| `nt-x86/RDCSMB.INF` | 10410 | `d9ab99cb01289a9be84d00fb5fa6d581adc746f747422a47fd72ecf547aa5ce8` |
| `nt-x86/RDCSMB.SYS` | 114688 | `087b997c47d81a2a5e03cd61c69e4c91222464fdc84d683da195504350d6c561` |
| `nt-x86/RDCSMOU.INF` | 3424 | `5c1bac50449bebcabc85580d4947b45a379e41f2e1584a0c086b668ca1cde0a3` |
| `nt-x86/RDCTCHU.INF` | 19905 | `eef8c7a58158479223373e082d74a3ac2c299b927bd5dba923d9773a49b9ad11` |
| `nt-x86/RDCTOUCH.INF` | 5237 | `dec662436c016566adce1c42bfb03b3acb52057c189f5c1ff1645d3bd35472a2` |
| `nt-x86/RDCTOUCH.SYS` | 154624 | `16e7e5da9ab9552a78e8eb8fcfa0d3dd86d55c59c242826ee8f1718d27267865` |
| `nt-x86/RDCUPAD.SYS` | 33952 | `fa574a513a2eb91fc7533be6712cd1a853a5064ef995693c0043303cec46e7e3` |
| `nt-x86/RDCUPAD2.INF` | 13958 | `bafa865c1f13067cafb9913847b34a5ff2fc7cfec15ee532884bb18cae7a84c3` |
| `nt-x86/RDCUPADX.INF` | 7382 | `47727be257c5cda0a021c873df333d278d689cdf1cd24b713b9d1e5cc9c36ca5` |
| `nt-x86/RDCUTAPL.INF` | 5642 | `cf68ffc6bcfe5782c13cff53983e8259425a430997ec8a0ce2d1f43d55a4bbd5` |
| `nt-x86/RDCUTPAD.INF` | 2144 | `31d6b6a8655f12daf84c82a215b7a97d035a3e88975a7cbc61750073d166c6db` |
| `nt-x86/RDCUTPAD.SYS` | 43200 | `40719b042005a1fe90d1da984e8343a702d1a536c11bf65cc05c38900e9df3c3` |
| `nt-x86/SETUP.EXE` | 373248 | `0fa436878a78bc912f4cb8ed89cc8515627291b5785fdce7335b65dfc6d195fe` |
| `nt-x86/plati2c.cat` | 19399 | `d7797b295ac6b9ca030534923e2c0a2706c5fcabb86665bfc5d905395b59cf0b` |
| `nt-x86/rdchidi.cat` | 2715 | `c56c1c16645d84c9edb3a19b12a9083ba9d182422565e5d6f9f3f2b734e920a9` |
| `nt-x86/rdchidk.cat` | 2715 | `91a1af9be2d0e9c48c15a9d00ee40640f1a7c055a1df6ca4fe8496c6568fa516` |
| `nt-x86/rdchidm.cat` | 2715 | `5d5ba4e87b76522fd77b1d672504fdd5e6969edebac36fd945867e7f6d3c2f76` |
| `nt-x86/rdchidu.cat` | 2585 | `e0169d5d3241b6bdd2576a5b3e08dd088d45e12566047a263a6301ecbe10e654` |
| `nt-x86/rdcps2.cat` | 2889 | `9033c381a8c0a5fa85a6e1f6e09a4b56683f0d749476ca75647ff6c27c14f1c1` |
| `nt-x86/rdcskbd.cat` | 8409 | `4ca03bcdec35544565ad6ce593011b960a0c65fcb0294804f0bcb9e9b837ece1` |
| `nt-x86/rdcsmb.cat` | 8407 | `b393242a0c7f8cf4ab4ca5020f58141946121c54b8c83b4e4992b5b962dc285d` |
| `nt-x86/rdcsmou.cat` | 8409 | `98d22439c67c86a5db2ec0653c4342a1009d4ecf4c379fa666d01b0c77f2ee8d` |
| `nt-x86/rdctchu.cat` | 8084 | `6d7267ea5fed36539fcd3576b2d676d303bcbf334c40320f63adf019cf405f86` |
| `nt-x86/rdctouch.cat` | 3302 | `2f4c0e8dc83c726dabc112c8445742f45418c8a682bba3189eef0fae9c4a8a65` |
| `nt-x86/rdcupad2.cat` | 28147 | `512861b36b8f8ac28c745ed27555fb362cd17bed51269fe3239094e8c7d0d137` |
| `nt-x86/rdcupadx.cat` | 14513 | `1a48212b844b5e13cc3168b89f4f9739519f198a39383f5ebc0f5fef8878ff6d` |
| `nt-x86/rdcutapl.cat` | 5131 | `120ae8009b46f7458a5dd700d7c08ef10eebbad178e8f032eee555ceff3c3023` |
| `nt-x86/rdcutpad.cat` | 2629 | `b765897dc55cf06935f73dfd82b13bce4f7f2cb312e635a4865d4910d706b5ab` |
| `nt3-4/PLATI2C.SYS` | 198656 | `0bd520c4f7baae3fa744cd526a04a258296b5b9ecf88ce65fefcd40e788490bb` |
| `nt3-4/RDCHCFN.EXE` | 534016 | `5acb0ea13f37a6ddfc4ff13b843b2750a8ace4f979d8d0491205dd63a781722b` |
| `nt3-4/RDCHCMD.EXE` | 399872 | `2f18c3af3282bba5d28cf859fa7436d2cb4b93108cbe070fb15c73d11dc9d8c1` |
| `nt3-4/RDCHID.CPL` | 8192 | `7f2441dbb6622ede62b8d65ac2e3e63b92379d8401d10b328fcac1a7fe0f292f` |
| `nt3-4/RDCHIDI.INI` | 3747 | `82227cffcfe062965e6c036cc9bb5d172290ef03949f07019de07b02584f0502` |
| `nt3-4/RDCHIDI.REG` | 3036 | `ef3e35b35d974ffe15e31a7a1ec00a574b89253933c751e4dbad3d05bb3dac8c` |
| `nt3-4/RDCHIDI.SYS` | 150528 | `2027e7db1963e5a140ef82e5c0058c307d66c7ff8c9a2c59e9557a93d075235c` |
| `nt3-4/RDCHMON.EXE` | 231424 | `f0bc255ac52bf44ace26f51fd732ba560d98d12c426f9be8db05b6a92c9b21df` |
| `nt3-4/RDCPS2.INI` | 2968 | `2e419c9b4f998487b4c878bd6f91aaa0fbccec54a68ef9d2b59124d95d11cb73` |
| `nt3-4/RDCPS2.REG` | 2427 | `44c9a265d40d0628f0c430cbbdd520e9fd28d156636e13307b04e30804169461` |
| `nt3-4/RDCPS2.SYS` | 141312 | `b6632222f3eb7ef6e97db9e5627ee9a02c591b2b0a4d524934c7edee7af2ee08` |
| `nt3-4/RDCSMB.INI` | 3063 | `a25597633716410f2b07fc39fbaa70cd8cd15024e9bb6bf998431c491e7244f1` |
| `nt3-4/RDCSMB.REG` | 2479 | `623004253f7d1b0a55546520ecc79e9987403128b3db54e9e0d497e8e20e60d4` |
| `nt3-4/RDCSMB.SYS` | 145920 | `6514cb11fbb550374a2a0bab187cbcd675754b22acd18d1a8675b5bdc504ef0c` |
| `nt3-4/RDCTOUCH.SYS` | 263136 | `14900e343220c0feb6eedd622ca34933e23029704515efd91f7a4f774f61b6f9` |
| `nt3-4/RDCTSER.INI` | 2859 | `0881dfe5301e69f8dc7a51116d15e97ebb70be294d601aea0665f19359d7401c` |
| `nt3-4/RDCTSER.REG` | 2326 | `800253599abfa062784fecfb4477437eb1ede30e46f9a04da7b818c80b1d8aa6` |
| `nt3-4/RDCTSER.SYS` | 135680 | `9c703dc2bdbc5601b89eaead7e8cda0330d126236f2100f99c357dc8733e8d81` |
| `nt3-4/RDCUPAD.SYS` | 37728 | `401454599de8b8af26f5964fb203ace7fb7503bf1a6b07ada55ba9b35980fcf1` |
| `nt3-4/RDCUPJOY.DLL` | 5120 | `a7ed8695ad576b8f60f4095117dd3295e41af5eaf7a28ff1acfd309b4f123e18` |
| `nt3-4/RDCUTPAD.SYS` | 43200 | `40719b042005a1fe90d1da984e8343a702d1a536c11bf65cc05c38900e9df3c3` |
| `nt3-4/SETUP.EXE` | 399872 | `0b9ff29b3bf995ce9dbfdadd5a84f1064de916621bfe0956bf2e851d23fb19d9` |
| `readme.txt` | 10338 | `fffd64709cf7aac39a497878b40e3aa86d735ca6c94bf1abc3ff4293b5f5ce1a` |
| `tools/RDCHCF32.EXE` | 538624 | `dd681ce0c2b1ce41d94e1a99cb8d2070639193cbc9de38edda09ac10d7971645` |
