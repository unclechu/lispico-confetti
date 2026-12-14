rec {
  commit = "a84e8876f3bdb89db1ca59afb0a95f19897ddce8";
  hash = "sha256:1m8028imjkn4yivys1p9jypd6ajav0fqr36qib7pxi4b7vy79rbw";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
