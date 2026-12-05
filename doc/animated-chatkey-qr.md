# Animated Chatkey QR Interoperability

This is a public-contact transport, not a change to chatkeys, payment addresses,
SMSG encryption, transaction formats, or consensus. Only chatkey-sharing QRs
animate; receiving addresses and payment-request QRs remain static.

## Payload

Frames use Blockchain Commons Uniform Resources, type **`ur:bytes`**, with the
standard Bytewords/minimal and fountain encoding. The UR CBOR value is one
definite-length byte string containing the UTF-8 bytes of the existing URI:

```text
verge:<routing-address>?chatkey=<percent-encoded-QXchat1-public-key>&label=<optional-percent-encoded-label>
```

There are no secret keys, wallet backups, or seed words in the QR. The label and
public contact details are visible to anyone with the animation. Saving a GIF
does not encrypt these details.

The encoder caps UTF-8 URI payloads at 8,192 bytes and fragments at 160 bytes.
A loop contains the initial systematic frames and an equal number of fountain
repair frames, up to 128 frames total, displayed at 250 ms per frame. Scanners
may start anywhere in the loop. Duplicate and out-of-order frames are normal;
missed frames can be recovered from repair frames or a subsequent loop.

## Mobile Scanners

Use an existing compatible UR implementation, such as Blockchain Commons URKit
for Swift or Hummingbird for Java. A normal camera's single-QR text scanner does
not assemble multipart URs by itself. Feed decoded QR strings into a **bounded**
UR decoder, validate both checksums, require type `bytes`, and unwrap exactly
one CBOR byte string before parsing the Verge URI. Limit input strings, message
length, fragment count, decoder memory and session lifetime before allocation;
do not mix different-message fragments. Reject trailing CBOR data or invalid
UTF-8. Decode URI query values once, not repeatedly.

The recovered `QXchat1` key must pass the existing canonical chatkey/checksum,
network and routing-address/public-key binding checks before being saved or used
for messaging. UR checksums are transport integrity, not contact authentication.
Verify the existing contact fingerprint through an independent channel when
authenticity matters. Keep ordinary pasted-chatkey support as an alternative.

## Rendering And Export

Each frame uses QR error correction level H, a fixed symbol size, black/white
pixels, integer module scaling and a four-module quiet zone. All animated
chatkey frames include the thin hollow V, which preserves finder, alignment,
timing, format and version modules. No payment QR has a V added by this change.

GIF export streams the entire sequence, loops indefinitely, and preserves exact
monochrome pixels without resampling or dithering. An atomic save reports write
errors without replacing an existing destination with a partial file. Copying
or dragging the animated QR transfers its complete text URI, not one incomplete
animation frame. Saving the GIF is the complete animated-image sharing path.

Qt tests check upstream UR vectors, dropped/reordered/duplicate-frame recovery,
GIF pixel round-trips and animation lifecycle. The PQ GUI workflow independently
decodes every frame of the V-marked GIF and compact PNGs with ZXing-C++.
Physical phone-camera tests remain necessary, especially with glare, display
scaling, image recompression, small screens and third-party email previews.
