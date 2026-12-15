rec {
  commit = "05be777df25d2b0412262e101f8bfb57b11fed0f";
  hash = "sha256:0x19v9qjqr95chkigwm2c4d9vhwgydv9wapysh89rsb07xagdyz4";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
