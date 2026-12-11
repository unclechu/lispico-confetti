rec {
  commit = "88857042b92866aa5d16108aef5ad06257ea60ae";
  hash = "sha256:0a0zxb0yd4m6295fa5immjz3g3w9mf78dg0bpr81zw67jzgjiz9z";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
