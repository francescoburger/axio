# Axio

Axio is a wireless motion tracker that uses the Bosch BNO055. It sends motion
data over OSC and runs a local web dashboard.

The firmware has been tested on the Seeed XIAO ESP32C3 and XIAO ESP32S3.
Other boards remain untested.

## Repository map

| What you need | Where to look |
| --- | --- |
| Main firmware | [Arduino sketch](firmware/Axio/Axio.ino). Keep the entire `firmware/Axio/` folder together. |
| PCB and wiring | The PCB project will provide the wiring and electronics assembly instructions. |
| 3D enclosure | The case project will provide the print files and enclosure assembly instructions. |
| Firmware development | [Firmware reference](docs/firmware.md) |

## Connect to a tracker

- On the same Wi-Fi network as Axio, open `http://axio.local/`. With multiple
  trackers, this address opens whichever tracker owns the shared name. Use
  **Network** or a peer link to find an individual tracker. Use the tracker's IP
  address if `.local` names do not resolve on your network.
- If Axio is offline, join its `Axio-<Tracker ID>` Wi-Fi access point and open
  `http://192.168.4.1/`. The default WPA2 password is `12345678`. If a password
  was saved for the access point, use that password.
- In **Network**, add and order saved Wi-Fi networks, enable **Autoconnect**
  for the ones you want Axio to try, then select **Apply**. When Axio joins a
  saved network, its access point closes. Rejoin that Wi-Fi network to keep
  using the dashboard. If every saved network has Autoconnect disabled, use
  the access point to change the settings.

The dashboard has no user authentication. Use it on a trusted local network.

## Use the dashboard

| Page | What you can do |
| --- | --- |
| **Overview** | Set the Tracker ID, open discovered trackers, restart Axio or request sleep in button mode. |
| **Motion** | View motion data and select **Calibration** in the pose you want to use as the orientation reference. |
| **OSC** | Set destinations, choose data fields, set the send interval and configure remote calibration. |
| **Network** | Manage saved networks, priorities and Autoconnect. Find the tracker's current IP and hostname. |
| **Diagnostics** | Check sensor status, sample rate, Wi-Fi signal and OSC send errors. |

Calibration changes the orientation reference until the next restart. Set the
reference again after a restart if your setup needs it. The battery indicator
shows measured voltage when available.

## Send OSC

1. Start an OSC receiver. In **OSC → Destinations**, enter the receiver's IPv4
   address and UDP port. When connected to Axio's access point, use the
   receiver's IP on that network. Update the destination if the IP changes
   after switching to your usual Wi-Fi.
2. Set **Main Address** and **Send Interval**, then select the fields to send.
   The preview shows the addresses and argument order. Use `{id}` to insert
   the Tracker ID in an address. The interval requests a send cadence based
   on fresh motion samples.
3. Select **Validate** to check the draft, then **Apply** to save and activate it.

## Calibrate over OSC

Hold Axio in the pose you want to use as the orientation reference and send
`/calibration` to the tracker's IP on UDP port `16889`. If you customized
**Calibration Address** or **Listen Port** under **OSC → Advanced**, use those
values. Enable **Calibration Acknowledgement** to send a confirmation to the
selected OSC destination.

## Power and LED feedback

With a maintained switch, use its on and off positions to wake Axio or put it
into deep sleep. With button power control, hold for about three seconds to
wake. While Axio is running, a short press and release calibrates the reference.
Hold for five seconds and release to enter deep sleep. In button mode, wake
Axio with a fresh press after a restart or power restoration.

The LED flashes once at startup and twice after successful calibration. In
button mode it flashes three times before deep sleep. Switch-controlled
shutdown turns it off.
