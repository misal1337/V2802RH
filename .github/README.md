# WaveOS for the V2802RH

**Open-source firmware for the VSOL V2802RH fiber ONU.** Each of its two LAN ports can have its own internet connection, and everything is set on one clear page, on any screen.

[**Download**](https://github.com/misal1337/V2802RH/releases/latest) · [Install](#install) · [Update](#update) · [Back to VSOL's firmware](#back-to-vsols-firmware) · [GPON only, no EPON](#gpon-only-no-epon) · [Known limits](#known-limits)

| Dark | Light |
| :---: | :---: |
| ![The overview in the dark theme](../docs/screenshots/v2802rh-overview.png) | ![The overview in the light theme](../docs/screenshots/v2802rh-overview-light.png) |

The pictures on this page show sample data.

## What it does

- **Two ports, two connections.** Blue (2.5G) and yellow (1G) can each be Bridge, PPPoE, DHCP or Static IP, or share one connection.
- **Finds the VLAN for you.** Auto finds your operator's internet VLAN and follows it when it changes. Passthrough and Manual are there too, and **Detect VLAN** shows what the operator has set up.
- **IPv4 and IPv6**, or only one of them, for PPPoE.
- **Identity.** GPON serial number, PLOAM password, LOID and OMCI values on one page, with a mark where the operator's side sees the same.
- **Fiber health.** Light levels, temperatures, errors and the registration steps.
- **Port forwarding, Dynamic DNS and a client list.** Dynamic DNS can also get a certificate for the name from Let's Encrypt or ZeroSSL.
- **Updates from the page.** Choose a file, and your settings stay.
- **No default password.** You set it on first use. The user is `admin`.
- Dark and light, phone to 4K, in English, Spanish and Polish.

![Internet connections: PPPoE on the blue port and a static IP on the yellow port](../docs/screenshots/v2802rh-internet.png)

<details>
<summary><b>More pictures</b>: Identity, port forwarding, Dynamic DNS</summary>

![Identity](../docs/screenshots/v2802rh-identity.png)
![Port forwarding](../docs/screenshots/v2802rh-port-forwarding.png)
![Dynamic DNS](../docs/screenshots/v2802rh-ddns.png)

</details>

## GPON only, no EPON

VSOL's firmware can work on GPON and EPON lines. **WaveOS works on GPON lines only.**

- On an EPON line the ONU will not come online with WaveOS. Stay on VSOL's firmware.
- It is not a setting you can turn on. EPON needs its own driver and its own way of registering with the operator, and WaveOS has neither.
- Remote management by the operator over TR-069 (CWMP) is not included either.

**Not sure which one you have?** Look at the status page of VSOL's firmware before you install, or ask your operator.

## Before you install

- **This ONU has room for one firmware only.** There is no second copy to fall back on, so **the power must stay on** during every step. If a write is cut short, the ONU may not start again without opening it.
- **Write down your settings** from VSOL's page: GPON serial number, PLOAM password, LOID, VLAN, and the PPPoE user name and password.
- If you have a 3.3 V flash programmer, save a copy of the whole flash chip first. Keep it private: it holds your ONU's serial number and laser calibration.
- Start from VSOL's firmware **V1.2.2**, the version the installer was made for. If yours is different, [get V1.2.2](#back-to-vsols-firmware) and install it from VSOL's own update page first.
- You do this at your own risk.

## Install

It takes two files because VSOL's page has too little memory for the full one. Download both from the [latest release](https://github.com/misal1337/V2802RH/releases/latest):

| File | Where it goes |
|---|---|
| `STEP-1-V2802RH-installer.img` | VSOL's own firmware update page |
| `V2802RH-v0.10.img` | The installer's page |

1. **Connect a PC** to the ONU with a cable. The fiber can stay connected.
2. **Step 1.** Open VSOL's page, go to its firmware update page, choose `STEP-1-V2802RH-installer.img` and start it. Wait about a minute while the ONU restarts.
3. **Open the installer's page:**
   - PC on the **blue** port: `http://192.168.0.1`
   - PC on the **yellow** port: `http://192.168.1.1`

   If it doesn't open, unplug the network cable from the PC and plug it in again, so that the PC gets a new address.
4. **Step 2.** Choose `V2802RH-v0.10.img` and click **Install**. Leave the power on. It takes about 3 minutes.

   <img src="../docs/screenshots/v2802rh-installer.png" alt="The installer's page with the WaveOS file chosen" width="540">

5. **Open WaveOS** at `https://192.168.0.1`, with the PC on the blue port. The browser warns about the certificate because the ONU made it itself; accept it once.
6. **Sign in** as `admin` and set your password. Keep it safe: the ONU has no button that resets it.
7. **Check Identity** against what you wrote down, then set up your connection under **Internet**. Blue starts as a bridge with the VLAN on Auto, so your router needs no VLAN.

## Update

You need only the `V2802RH-v….img` file. Don't upload the step 1 file here.

1. Open **System**, then **Software**, and click **Upload new software**.
2. Choose the file, enter your admin password and click **Write**.
3. Leave the power on. The page comes back by itself in about two minutes.

Your settings stay, unless you turn on **Also restore factory settings**. The ONU checks the whole file before it writes anything and refuses a damaged one or one for another device.

![Updating from the Software page](../docs/screenshots/v2802rh-update.png)

## Back to VSOL's firmware

The same page takes VSOL's own file.

1. Download VSOL's official firmware, `V2802RH_V1.2.2_261019_S1332.img`, from [this V2802RH guide](https://viniciuspaes.com/redes/tutorial-substituir-modem-fibra-ftth-modem-vsol-v2802rh/) (in Portuguese). To check the download, its SHA-256 is:

   ```
   06abe26500caac9959b960b8bded1274dbea12f906318e0583ef438507f27ed5
   ```

2. In WaveOS open **System**, then **Software**, and click **Upload new software**.
3. Choose VSOL's file, enter your admin password and click **Write**.

   ![Going back: VSOL's file chosen on the Software page](../docs/screenshots/v2802rh-back-to-vsol.png)

4. Leave the power on. The ONU restarts into VSOL's firmware, at the address it had before you installed WaveOS.

WaveOS doesn't touch the place where VSOL's firmware keeps its settings, so your old ones should still be there. The step 1 installer's page takes VSOL's file too, if you change your mind halfway.

This way back passes our automatic tests, but nobody has reported it from a real ONU yet. If you use it, please [tell us how it went](https://github.com/misal1337/V2802RH/issues).

## Known limits

- **Blue on Bridge with yellow on Static IP:** in some earlier tests the router on the blue port got no PPPoE. If that happens, set yellow to Bridge.
- **PPPoE on both ports:** only the first one gets IPv6.
- **New in v0.10 and tested in simulation only:** port forwarding, Dynamic DNS, certificates and the client list. Bridge, PPPoE and Static IP have run on a real ONU and line since v0.9.
- Tested on few lines so far. Reports from other operators are welcome.

## If something goes wrong

| What you see | What to do |
|---|---|
| VSOL's page says **memory is not enough** | You chose the full file. Use the step 1 file there. The ONU restarts and nothing was written. |
| The installer or WaveOS page doesn't open | Check the port and the address above, type `http://` or `https://` as shown, and plug the cable in again. |
| The page opens but the fiber doesn't connect | Compare **Identity** with the values you wrote down. Make sure the line is GPON. |
| The fiber is connected but there is no internet | Turn the VLAN off on your router, or choose **Passthrough** and set it there. **Detect VLAN** shows the operator's VLANs. |
| The ONU doesn't start any more | [Open an issue](https://github.com/misal1337/V2802RH/issues) and don't open the ONU yet. Its boot loader can take a new firmware through the yellow port. |

Never post your serial number, PLOAM password, LOID, PPPoE login or a copy of the flash.

## The hardware

| | |
|---|---|
| Chip | Realtek RTL9601D |
| Memory | 32 MB RAM, 4 MB flash |
| Optics | GN25L95 |
| Blue port | 2.5 Gbit/s, RTL8221B |
| Yellow port | 1 Gbit/s |

## For developers

This is the WaveOS tree with the V2802RH as a board of its own: [`br2-external/board/vsol_v2802rh`](../br2-external/board/vsol_v2802rh). It builds with `BOARD=vsol_v2802rh`; the [building guide](../docs/handbook/building.rst) has the details. The update of a board with one firmware is in [`onu-utils/src/single.c`](../onu-utils/src/single.c), the step 1 installer in [`onu-utils/src/onu-installer.c`](../onu-utils/src/onu-installer.c).

License: GPL-2.0-only. The product picture belongs to its maker and is [not covered by it](../LICENSES/LicenseRef-V2802RH-Picture.txt). WaveOS stands on [ReefOS](../README.md) and [BuchOS](https://github.com/saquili/open-dfp-34x-2c); thank you to both. WaveOS is not made or supported by VSOL.
