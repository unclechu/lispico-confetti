rec {
  commit = "12c61a55392ce9aea249233a799f50d5726cff3c";
  hash = "sha256:14ng1igimlzgxfkz02n905dkl0cl8w81fa3dpf9q2anzrpz8bkmz";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
