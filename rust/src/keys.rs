//! Parse Ed25519 keys with the native OpenSSH and OpenPGP readers.

use std::{
    ffi::{CString, c_char},
    path::Path,
};

use crate::{Error, check};

unsafe extern "C" {
    fn browser_client_parse_ssh_private_key(path: *const c_char, secret: *mut u8) -> i32;
    fn browser_client_parse_ssh_public_key(line: *const c_char, public: *mut u8) -> i32;
    fn browser_client_parse_gpg_private_key(armored: *const c_char, secret: *mut u8) -> i32;
    fn browser_client_parse_gpg_public_key(armored: *const c_char, public: *mut u8) -> i32;
    fn browser_client_parse_gpg_private_key_binary(
        key: *const u8,
        len: usize,
        secret: *mut u8,
    ) -> i32;
    fn browser_client_parse_gpg_public_key_binary(
        key: *const u8,
        len: usize,
        public: *mut u8,
    ) -> i32;
    fn asciichat_rust_v1_wipe(bytes: *mut u8, len: usize);
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct PublicKey([u8; 32]);

impl PublicKey {
    pub fn from_openssh(line: &str) -> Result<Self, Error> {
        let line = c_string(line)?;
        let mut key = [0; 32];
        check("OpenSSH public key", unsafe {
            browser_client_parse_ssh_public_key(line.as_ptr(), key.as_mut_ptr())
        })?;
        Ok(Self(key))
    }

    pub fn from_openpgp(input: OpenPgp<'_>) -> Result<Self, Error> {
        let mut key = [0; 32];
        let code = match input {
            OpenPgp::Armored(text) => {
                let text = c_string(text)?;
                unsafe { browser_client_parse_gpg_public_key(text.as_ptr(), key.as_mut_ptr()) }
            }
            OpenPgp::Binary(data) => unsafe {
                browser_client_parse_gpg_public_key_binary(
                    data.as_ptr(),
                    data.len(),
                    key.as_mut_ptr(),
                )
            },
        };
        check("OpenPGP public key", code)?;
        Ok(Self(key))
    }

    pub fn as_bytes(&self) -> &[u8; 32] {
        &self.0
    }
}

pub enum OpenPgp<'a> {
    Armored(&'a str),
    Binary(&'a [u8]),
}

/// An owned Ed25519 secret key. The byte storage is wiped on drop.
pub struct PrivateKey(Box<[u8; 64]>);

impl PrivateKey {
    pub fn from_openssh(path: &Path) -> Result<Self, Error> {
        let path = c_string(path.to_str().ok_or(Error::InvalidKey)?)?;
        let mut key = Self(Box::new([0; 64]));
        check("OpenSSH private key", unsafe {
            browser_client_parse_ssh_private_key(path.as_ptr(), key.0.as_mut_ptr())
        })?;
        Ok(key)
    }

    pub fn from_openpgp(input: OpenPgp<'_>) -> Result<Self, Error> {
        let mut key = Self(Box::new([0; 64]));
        let code = match input {
            OpenPgp::Armored(text) => {
                let mut text = c_string(text)?.into_bytes_with_nul();
                let result = unsafe {
                    browser_client_parse_gpg_private_key(text.as_ptr().cast(), key.0.as_mut_ptr())
                };
                unsafe { asciichat_rust_v1_wipe(text.as_mut_ptr(), text.len()) };
                result
            }
            OpenPgp::Binary(data) => unsafe {
                browser_client_parse_gpg_private_key_binary(
                    data.as_ptr(),
                    data.len(),
                    key.0.as_mut_ptr(),
                )
            },
        };
        check("OpenPGP private key", code)?;
        Ok(key)
    }

    pub fn as_bytes(&self) -> &[u8; 64] {
        &self.0
    }
}

impl Drop for PrivateKey {
    fn drop(&mut self) {
        unsafe { asciichat_rust_v1_wipe(self.0.as_mut_ptr(), self.0.len()) };
    }
}

fn c_string(text: &str) -> Result<CString, Error> {
    if text.is_empty() {
        return Err(Error::InvalidKey);
    }
    CString::new(text).map_err(|_| Error::InvalidKey)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_a_public_key_and_rejects_invalid_input() {
        let key = PublicKey::from_openssh(
            "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAINdamAGCsQq/1Uv+08lkBzoO4XLz2qYjJa8CGmj3B1Ea test",
        )
        .unwrap();
        assert_eq!(&key.as_bytes()[..4], &[0xd7, 0x5a, 0x98, 0x01]);
        assert!(PublicKey::from_openssh("ssh-ed25519 invalid").is_err());
        assert!(PublicKey::from_openpgp(OpenPgp::Binary(&[0])).is_err());
        assert!(PrivateKey::from_openpgp(OpenPgp::Armored("bad data")).is_err());
    }
}
