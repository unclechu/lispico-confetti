rec {
  commit = "9f36951a09adf3dfca9fb3e82b497613389eabbe";
  hash = "sha256:1g0xdz7ncvp87rizl8f6pysm0z6axhgan7p7n908fy8vsrd186mi";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
