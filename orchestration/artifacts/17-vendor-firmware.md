# 17. Stock Wi-Fi / Bluetooth firmware (G998BXXSJHZC2)

Location: `firmware-stock/vendor-fw-HZC2/` (laptop) and `/home/<user>/firmware/vendor-fw-HZC2/` (container 192.0.2.21). Proprietary: do not push or upload.

## Tools
Debian 13 container: lz4 1.10.0-4, simg2img (android-sdk-libsparse-utils 34.0.5-12), debugfs (e2fsprogs 1.47.2), python3 3.13.5, erofs-utils 1.8.6 (installed, unused). `apt-cache search lpunpack` showed none (run as `build`, with a sources permission warning); a small local pure-Python LP metadata reader was used (nothing fetched from the net), then removed.

## Image
- AP tar member `super.img.lz4` -> Android sparse (11.4 GB) -> raw 11,744,051,200 bytes.
- Dynamic partitions: system 8,042,573,824; vendor 1,742,929,920; product 1,648,766,976; odm 4,349,952 bytes.
- vendor is **ext4** (volume "vendor"); extracted with `debugfs rdump`, not mounted.
- Intermediates deleted; AP tar untouched.

## Verification
- `bcmdhd_sta.bin_c1`: `Version=20.80.87.4 (wlan=r1074309 c1 release)`, matching the live phone.
- `nvram.txt_ES40_semco_c1` header: `SEMCO SWB-E53(4389c1) ES4.0 module_201116`.
- `bcm4389C1_semco.hcd` contains `BCM4389C1 SEMCO E53 ES40` (checked in the trimmed copy).
- sta.bin_c0, clm.blob and nvram ES32_semco_c0 match the upstream README sha256 prefixes (7ddb80fc, d52bc311, e8f03991).
- `docs/p3s-abox-audio-audit.md` lines 434-436 list `234e3abe...` (.bin) and `bb111969...` (.txt) for the packaged ramdisk: identical to `bin_c1` and `nvram ES40_semco_c1` here.
- `SHA256SUMS` verified on both machines.

## Mapping
```
Source: G998BXXSJHZC2 vendor partition. Target: /lib/firmware/<dir>/

brcm/brcmfmac4389-pcie.bin       <- firmware/wifi/bcmdhd_sta.bin_c1         (copy)
brcm/brcmfmac4389-pcie.clm_blob  <- firmware/wifi/bcmdhd_clm.blob           (copy)
brcm/brcmfmac4389-pcie.txt       <- firmware/wifi/nvram.txt_ES40_semco_c1   (copy)
brcm/BCM.samsung,p3s.hcd         <- firmware/bcm4389C1_semco.hcd            (NOT a plain copy)
    first 11 bytes removed (HCI record 4c fc 08 e8 23 2c 00 99 92 02 00: Write_RAM to 0x002c23e8),
    so the file starts at the BRCMcfgS 0x00250000 record, as p3s-rescue/firmware/README.md requires.
    The untouched original stays at firmware/bcm4389C1_semco.hcd. Not tested on hardware.
brcm-p3s/*                       <- firmware/wifi/ (stock names; fallbacks for p3s-pcie-init --select-fw)

No board-suffixed copies (e.g. brcmfmac4389-pcie.samsung,p3s.txt): the initramfs lists only the plain names.
```

## Names the target expects (quoted)
- `p3s-rescue/initramfs/init` line 196: `for _fwf in brcmfmac4389-pcie.bin brcmfmac4389-pcie.clm_blob brcmfmac4389-pcie.txt BCM.samsung,p3s.hcd; do`; lines 106-107: `/lib/firmware/brcm` and `/lib/firmware/brcm-p3s`.
- `p3s-rescue/firmware/README.md` line 13: "`bcm4389C1_semco.hcd` starting at `BRCMcfgS` `0x00250000` with the 11-byte pre-Minidriver AXI header removed".
- `drivers/bluetooth/btbcm.c` lines 651-667, in order: `"brcm/%s%s.%s.hcd"` (hw_name, postfix, board_name), `"brcm/%s%s.hcd"`, `"brcm/BCM%s.%s.hcd"`, `"brcm/BCM%s.hcd"`.
- `brcmfmac/of.c` (no `brcm,board-type` found for p3s in the dts): "Set board-type to the first string of the machine compatible prop", so `samsung,p3s`.
- `brcmfmac/firmware.c` line 638: `kasprintf(GFP_KERNEL, "%s.%s%s", base, board_type, suffix)`, tried first (e.g. `brcmfmac4389-pcie.samsung,p3s.txt`), then `fallback:` (line 672) to the plain name. No suffixed copies were made: init and `--select-fw` write only plain names, so a suffixed file would shadow them.

## Uncertain
- Nothing was tested on hardware. `lib-firmware/brcm-p3s/` is an addition beyond the request. `/tmp/apt.log` (root-owned) remains on the container.
- Trimming the hcd follows the upstream README; neither variant was tested on the phone here.
- `10-packaging.md` section Firmware lists the C0 / ES3.2 files (upstream author's unit). This phone needs C1 / ES40: update that table (also check for scripts pinning C0 hashes).
- Wi-Fi files live in `vendor/firmware/wifi/` (10-packaging.md says the directory is undetermined).

## Files
| Size (bytes) | sha256 | Path |
|---|---|---|
| 14943 | `4dae7c43a6c7f5a3f4d67307f6ba1bf322debe3e5252ad8b237dca8edba48d72` | `etc/wifi/indoorchannel.info` |
| 373 | `decbbfe7a3036fd04002e5376e2c6b95cef1ef15b7213baf8ec7c05b2dcc89a4` | `etc/wifi/p2p_supplicant_overlay.conf` |
| 115 | `d8c1da2ba89a3d01e4fd59f3b950c80a73ed60971677d5369c09d0d1615a693c` | `etc/wifi/wpa_supplicant.conf` |
| 118 | `9b206cfa604f40ab474b510120f5c6c5436f8536fa2bbb6a4ae704b20a5b603c` | `etc/wifi/wpa_supplicant_overlay.conf` |
| 1056852 | `a5d0ad48cf18f3eaa7973010f86c2376a64274789d8bfcee7e6cf04f9e936d41` | `firmware/abox_tplg.bin` |
| 436251 | `7939469fb8b66ea39e111783e3f1591883ec14b2fedc0907dcc729ed53d25540` | `firmware/bcm4389B0_murata.hcd` |
| 436249 | `bcf2b318db0cff250d11c3ab423c518f5a0d5edd05bc0258fbd5ffdaafdc15fc` | `firmware/bcm4389B0_semco.hcd` |
| 488047 | `f28520aeda51c682865336ac4abf190ea2160254068977e902393e9543cacbc6` | `firmware/bcm4389C0_murata.hcd` |
| 488817 | `7b966d291a0d50caf618399c333c9ce330ec0bc78c46b532f1f5bd9f8a98f1a6` | `firmware/bcm4389C0_semco.hcd` |
| 268973 | `4b47a16e783dd0f90cc3b5ef47faaf2b77c5f1ed757e04ab0dce55c3fa166688` | `firmware/bcm4389C1_murata.hcd` |
| 351785 | `b5ddbe93dd50eb4c61e1bafe306f77b86fd22bc3772bb9d0315e661d5fcc50dc` | `firmware/bcm4389C1_semco.hcd` |
| 11504 | `48321ec86a0af8cd9d5980ee8cfe457837a245f332cbf19442814a4b96c85560` | `firmware/bt_vendor_rf.xml` |
| 443244 | `0414417a1decb6305c4919cda8bdcc1ed5f86edca26bed846f594b1f764861fa` | `firmware/calliope_dram.bin` |
| 2523768 | `8cf600aea7eaab88a07a79342db667dbd7ded74d6313675b3e0d5a75d81e77ea` | `firmware/calliope_dram_2.bin` |
| 83968 | `ae492b5d28f6790190d15a74824f61ec060adc23d14bce7ea4eec278e8131633` | `firmware/calliope_sram.bin` |
| 52616 | `5190a9e15eedb4f85ea1c715a59692f1d09fbd5bb61b8cd8cd01dce26eb846f9` | `firmware/calliope_sram_2.bin` |
| 984 | `25fd47f0d67facc1a79641f7531096f8556a12c481f182c376cb5687e7dce07d` | `firmware/cs35l40-bot-dsp1-spk-prot-calib.bin` |
| 4216 | `534f4cbb4fad1e3a4369b90d241bc35511ae6e19449169a2205daf7b6bd8e66f` | `firmware/cs35l40-bot-dsp1-spk-prot.bin` |
| 31780 | `e3c60f841f3d9043f3a942befe9cdebd1da3dd0a0dfac54dbf4713d07a5e77f9` | `firmware/cs35l40-bot-dsp1-spk-prot.wmfw` |
| 984 | `0b3a1bdcb55c3e163376cf93211c8b5dd11a16be9b7eabb3fa48bae245115234` | `firmware/cs35l40-rcv-dsp1-spk-prot-calib.bin` |
| 4216 | `9a60ec10663eca66bb519724f50fcba3738c20bb8462dd82c360461b636d5048` | `firmware/cs35l40-rcv-dsp1-spk-prot.bin` |
| 31780 | `e3c60f841f3d9043f3a942befe9cdebd1da3dd0a0dfac54dbf4713d07a5e77f9` | `firmware/cs35l40-rcv-dsp1-spk-prot.wmfw` |
| 38224 | `fb22d3b840865e9738c22574806484023e99935b4436e4cb2e3da35cf7f094bb` | `firmware/cs40l25a.wmfw` |
| 11048 | `47723d9f7afe7f37b87f63c48a5c571eed7642252f837aac4726c117f3c8a6e8` | `firmware/cs40l25a_cal.wmfw` |
| 100 | `d443205170bd4527b50fc9baa354bedb306d3ceeb3ffe3f284817496c53f93d8` | `firmware/cs40l25a_clab.bin` |
| 36260 | `3bc7b47b914c6b181c1ed1bc6fcb29574bcd1213514e0088d8bb65d4e82bbd37` | `firmware/cs40l25a_clab.wmfw` |
| 48 | `7385034603d3612f6eee1a7ad7071cba7dfaf47bda728c147be4613984a369f0` | `firmware/cs40l25a_exc.bin` |
| 48 | `0fa093c108afa8b0e6064051fdf33d23031f32b8b83d639f719e54944734e52d` | `firmware/cs40l25a_f0.bin` |
| 57440 | `d52bc311084ebfbfaf45ee2d483bf9de43438f6ef89e2cb43afa7d9d2300ce4c` | `firmware/wifi/bcmdhd_clm.blob` |
| 1458446 | `62f84b562b72564ea149bd1e306fc82faeface99c26ad04f672eae19be0d1177` | `firmware/wifi/bcmdhd_mfg.bin` |
| 1509278 | `853c292e675512507533cbc984c46d14c77fda8b4b49ef810eab304a020954be` | `firmware/wifi/bcmdhd_mfg.bin_c0` |
| 1433820 | `a3a76211af3f45af9efc625a72b154d6043996f380598f3e16ae83fe5f9d2007` | `firmware/wifi/bcmdhd_mfg.bin_c1` |
| 1682720 | `7cfe1c14406eb6b886bfb64597684c4fa28c3f43f3c3a9899c4327ee4012e3d6` | `firmware/wifi/bcmdhd_mon.bin_c0` |
| 1536462 | `6b7250188c792a9088ec557c1a0bb72192604e3ce1ff57db30777e66280d3317` | `firmware/wifi/bcmdhd_mon.bin_c1` |
| 1634242 | `605ce14910fcddef93aa62ff227b41c751895a8765a144b3ddaa7c405b0c71a9` | `firmware/wifi/bcmdhd_sta.bin` |
| 1678144 | `7ddb80fc031d54bbfabe2a1cd30a22c0d74728d0141281e6a84c811b42c718e8` | `firmware/wifi/bcmdhd_sta.bin_c0` |
| 1528114 | `234e3abe763343689ca8026003b87c80565cca7d08be56850d723b34a60f7e71` | `firmware/wifi/bcmdhd_sta.bin_c1` |
| 17978 | `aa73ca35804a826fbd55a62bb54b5188ead615813051060a915f1b5b8dc2d252` | `firmware/wifi/nvram.txt` |
| 20170 | `84f44d885da45bb54fa5008cc518c6d4ac14d08e2769d7bd6913e3bf443b72a8` | `firmware/wifi/nvram.txt_1wk_es40_c0` |
| 17514 | `215f53239dfd640005fc7e5c27bd7e9bbc9fa0e7cc29581cd85c7e3e7a0b97d1` | `firmware/wifi/nvram.txt_1wk_es41_c0` |
| 18361 | `9e1f1c4aed93a4a0080cca2906ad50fa48a615f42d2ed1c4d6574ba79ee00c41` | `firmware/wifi/nvram.txt_1wk_es42_c0` |
| 18361 | `5a49040c05253c32d53ce9a8f91d83d51075ced5325e4473ace636a1649f979b` | `firmware/wifi/nvram.txt_1wk_es43_c0` |
| 15958 | `4ff3fabfef49aef8e80f31d585416372ac08709d49ad48eb49cab8f2634377dd` | `firmware/wifi/nvram.txt_4389_3321` |
| 15958 | `4ff3fabfef49aef8e80f31d585416372ac08709d49ad48eb49cab8f2634377dd` | `firmware/wifi/nvram.txt_4389_3323` |
| 17792 | `1951c29af82277f6029dbafa7beeac6475a26ff96e588c39a0939e148333d208` | `firmware/wifi/nvram.txt_4389_3332` |
| 17999 | `2178c239d0bd53393fc75493fa0cdd9b4a485900b337f4a04ed4058a90374084` | `firmware/wifi/nvram.txt_ES30_semco_c0` |
| 17789 | `e8f03991c00612eb70e485372560ce0bec28767a35e9296dd81521b407d92025` | `firmware/wifi/nvram.txt_ES32_semco_c0` |
| 18005 | `bb111969049ad8a4243cbac88d36748a645d6fea2ce813dd607cfbae1ffde071` | `firmware/wifi/nvram.txt_ES40_semco_c1` |
| 920 | `f1cf410bc6997dd4449b5dd580c744c748668d24954006ec1b4bb879b51fe1c1` | `lib-firmware/MAPPING.txt` |
| 57440 | `d52bc311084ebfbfaf45ee2d483bf9de43438f6ef89e2cb43afa7d9d2300ce4c` | `lib-firmware/brcm-p3s/bcmdhd_clm.blob` |
| 1634242 | `605ce14910fcddef93aa62ff227b41c751895a8765a144b3ddaa7c405b0c71a9` | `lib-firmware/brcm-p3s/bcmdhd_sta.bin` |
| 1528114 | `234e3abe763343689ca8026003b87c80565cca7d08be56850d723b34a60f7e71` | `lib-firmware/brcm-p3s/bcmdhd_sta.bin_c1` |
| 17978 | `aa73ca35804a826fbd55a62bb54b5188ead615813051060a915f1b5b8dc2d252` | `lib-firmware/brcm-p3s/nvram.txt` |
| 20170 | `84f44d885da45bb54fa5008cc518c6d4ac14d08e2769d7bd6913e3bf443b72a8` | `lib-firmware/brcm-p3s/nvram.txt_1wk_es40_c0` |
| 17514 | `215f53239dfd640005fc7e5c27bd7e9bbc9fa0e7cc29581cd85c7e3e7a0b97d1` | `lib-firmware/brcm-p3s/nvram.txt_1wk_es41_c0` |
| 18361 | `9e1f1c4aed93a4a0080cca2906ad50fa48a615f42d2ed1c4d6574ba79ee00c41` | `lib-firmware/brcm-p3s/nvram.txt_1wk_es42_c0` |
| 18361 | `5a49040c05253c32d53ce9a8f91d83d51075ced5325e4473ace636a1649f979b` | `lib-firmware/brcm-p3s/nvram.txt_1wk_es43_c0` |
| 15958 | `4ff3fabfef49aef8e80f31d585416372ac08709d49ad48eb49cab8f2634377dd` | `lib-firmware/brcm-p3s/nvram.txt_4389_3321` |
| 15958 | `4ff3fabfef49aef8e80f31d585416372ac08709d49ad48eb49cab8f2634377dd` | `lib-firmware/brcm-p3s/nvram.txt_4389_3323` |
| 17792 | `1951c29af82277f6029dbafa7beeac6475a26ff96e588c39a0939e148333d208` | `lib-firmware/brcm-p3s/nvram.txt_4389_3332` |
| 17999 | `2178c239d0bd53393fc75493fa0cdd9b4a485900b337f4a04ed4058a90374084` | `lib-firmware/brcm-p3s/nvram.txt_ES30_semco_c0` |
| 17789 | `e8f03991c00612eb70e485372560ce0bec28767a35e9296dd81521b407d92025` | `lib-firmware/brcm-p3s/nvram.txt_ES32_semco_c0` |
| 18005 | `bb111969049ad8a4243cbac88d36748a645d6fea2ce813dd607cfbae1ffde071` | `lib-firmware/brcm-p3s/nvram.txt_ES40_semco_c1` |
| 351774 | `1796349cc651d39f9ff7263a7efc6ae3fa327ff9319c30c3d558cf7e02067bcb` | `lib-firmware/brcm/BCM.samsung,p3s.hcd` |
| 1528114 | `234e3abe763343689ca8026003b87c80565cca7d08be56850d723b34a60f7e71` | `lib-firmware/brcm/brcmfmac4389-pcie.bin` |
| 57440 | `d52bc311084ebfbfaf45ee2d483bf9de43438f6ef89e2cb43afa7d9d2300ce4c` | `lib-firmware/brcm/brcmfmac4389-pcie.clm_blob` |
| 18005 | `bb111969049ad8a4243cbac88d36748a645d6fea2ce813dd607cfbae1ffde071` | `lib-firmware/brcm/brcmfmac4389-pcie.txt` |
