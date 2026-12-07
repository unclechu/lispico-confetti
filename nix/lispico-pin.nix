rec {
  commit = "c2dea0dbbb18d56ae7243eba9ab23f3f6509fb8a";
  hash = "sha256:05dhgp0d7njralr60g42zmcr4fc8pi8s547p9sp5808vclv68cgx";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
