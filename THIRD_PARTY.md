# Third-party parts

Everything else in this repository is Tiglio OS code under the MIT license.

| Part | Where | Author | License |
|---|---|---|---|
| BearSSL 0.6, TLS library | `third_party/bearssl` | Thomas Pornin, https://bearssl.org | MIT, see `third_party/bearssl/LICENSE.txt` |
| Root certificates, Mozilla set as converted by the curl project | `third_party/cacert.pem` | Mozilla, https://curl.se/docs/caextract.html | MPL 2.0 |

BearSSL's `src` and `inc` folders are unmodified. `third_party/bearssl/compat` is ours.

Certificates expire and get revoked: replace `cacert.pem` with a fresh copy from time to
time. Tiglio does not check revocation.
