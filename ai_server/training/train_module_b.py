"""Train only Module B: soil moisture after 30 minutes."""

try:
    from .train_all import ensure_dirs, make_ds2_features, train_linear_module
except ImportError:  # Allow direct execution from the repository root.
    from train_all import ensure_dirs, make_ds2_features, train_linear_module


if __name__ == "__main__":
    ensure_dirs()
    features = make_ds2_features()
    train_linear_module(
        features,
        "soil_after_30m",
        "model_b_linear_30m.joblib",
        "B",
    )
    print("Module B training complete")

