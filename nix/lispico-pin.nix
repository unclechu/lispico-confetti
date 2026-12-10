rec {
  commit = "2396615eae7e5dd09b44ae3380a16fbc6914cf8e";
  hash = "sha256:0zdc18s5cagmb0ynal1s3f52pc22hlv7xxx9gqcyvlihz6ygizlf";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
