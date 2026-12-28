# Coffee machine

Shows what your espresso machine is doing: heating, ready, asleep or off. While it is ready, a bar counts down to standby.
Larger tiles have a key to wake the machine and one to switch its plug.

It needs the [Coffee Machine integration](https://github.com/timothy-gibson/ha-coffee-machine) in Home Assistant, which works
out the state from the smart plug your machine is on.

## Set up

1. Set up the Coffee Machine integration in Home Assistant.
2. Add this plugin to a screen in Tessera. The screen builds once.
3. In Layout, place the **Coffee machine** tile from the library's Plugins group.
4. In the inspector, choose your machine's **Status** sensor as the entity.
5. Under **Fill from a device**, choose your coffee machine. This fills in the Wake button and the Power switch.

## Your own photo

The tile shows the picture of the Status sensor. In Home Assistant, open the integration's **Configure** and fill in **Photo**
with the address of a picture in `config/www`, such as `/local/coffee/my-machine.png`. A PNG with a transparent background
looks best. Without a photo, the tile draws a small espresso machine.

Screens without the memory for pictures, such as the CYD, always show the drawn machine.

## Good to know

- The card turns orange while the machine heats and green while it is ready.
- A single cell has no keys. Tap it to open a card that has them.
- **Wake** and **Turn off** ask for a second tap within four seconds. Turn off **Ask first** in the inspector if you do not
  want that.
- Wake switches a mains-powered heating appliance off and on again. Keep an eye on it until you trust it.
