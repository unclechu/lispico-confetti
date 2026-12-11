rec {
  commit = "15a84ba4957f859b30e4262e2c91a656401d42e4";
  hash = "sha256:0kyn029kjwdyigpnqyr7y5rfjnz3kg5gm8drnqq0zj8rb09rcvpn";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
