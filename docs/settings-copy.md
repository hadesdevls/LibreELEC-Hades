# A copy of the settings with a password

*Since 3.0.* The installers for Windows and for Linux can copy the settings of a drive with LibreELEC Hades to a folder of the computer ([install.md](install.md#copy-the-settings)). With a password, which is the default, the copy is one file that ends in `.hades-copy`. LibreELEC Hades opens it in *Settings > LibreELEC > System > Restore Backup*. This page says what is inside, so that the copy can be opened and checked without LibreELEC Hades.

## Open it by hand

OpenSSL 1.1.1 or later is enough, on any system. This writes the backup, an ordinary `.tar.gz`, and asks for the password:

```sh
tail -c +1025 my.hades-copy | openssl enc -d -aes-256-cbc -pbkdf2 -md sha256 -iter 600000 -out settings.tar.gz
```

`tar -tzf settings.tar.gz` lists it. *Restore Backup* also takes that file as it is.

## Check that nobody changed it

This prints two lines that are the same when the copy is whole and the password is the right one (OpenSSL 3):

```sh
read -r -s -p "Password: " password
said() { head -c 1024 my.hades-copy | sed -n "s/^$1: //p"; }
key=$(openssl kdf -keylen 32 -kdfopt digest:SHA256 -kdfopt pass:"$password" -kdfopt hexsalt:$(said salt) \
  -kdfopt iter:$(said iterations) PBKDF2 | tr -d ':\n')
said mac
tail -c +1025 my.hades-copy | openssl dgst -sha256 -mac HMAC -macopt hexkey:$key | sed 's/.*= *//'
```

LibreELEC Hades does this by itself before it uses anything of a copy.

## The file

| Bytes | What |
| --- | --- |
| 0 to 1023 | Text, filled up to 1024 bytes with line ends. The first line is `LibreELEC Hades settings copy 1`; the lines `iterations:`, `salt:` and `mac:` say how it was made |
| 1024 to the end | What `openssl enc` writes: `Salted__`, 8 bytes of salt, and the backup in AES-256-CBC |

- **The backup** is a `.tar.gz` in GNU format, with the folders that *System > Backup* keeps: `.kodi`, `.config`, `.cache` and `.ssh`. The thumbnails and what the system makes again are left out, as in the copy before an update, and so are the data of the Docker add-on: the restore leaves the ones that are there in their place.
- **The key and the IV** of AES are 48 bytes of PBKDF2-HMAC-SHA256 of the password, with the salt that follows `Salted__` and 600,000 iterations.
- **`mac`** is the HMAC-SHA256 of every byte from 1024 on. Its key is another one: 32 bytes of PBKDF2-HMAC-SHA256 of the password, with the salt of the line `salt:` and the same iterations. It is made of what is already encrypted, so a wrong password, a change or a cut are seen before anything that comes out is used.
- **The password** is taken as UTF-8, in the form NFC. It is not kept anywhere: without it, nobody can open the copy.

## What it protects, and what it does not

- Whoever finds the file cannot read it: neither the settings nor the passwords that add-ons keep in them. A short password can be guessed by trying; a long one, or several words, cannot.
- The name of the file, its size and its date can be seen.
- A copy without a password, in the advanced options, is the `.tar.gz` alone, and anybody who has it can read it.
- A copy that somebody else gives you is theirs: it can bring add-ons and scripts. The restore keeps it inside the settings, as with any backup, and LibreELEC Hades names [what starts by itself](security-and-defaults.md#what-starts-by-itself).
