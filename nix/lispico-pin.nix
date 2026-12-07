rec {
  commit = "8382c1750bf0ec20e815b516b835bd5e93811c02";
  hash = "sha256:1b7mwrk0x0jlmvz7clncm17h1hh682qmf06q1q8dgbwpijcjzvxx";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
