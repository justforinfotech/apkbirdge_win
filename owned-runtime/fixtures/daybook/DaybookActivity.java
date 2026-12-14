package org.owned.daybook;

import android.app.Activity;
import android.os.Bundle;
import android.widget.Button;
import android.widget.TextView;

public final class DaybookActivity extends Activity {
    private boolean opened;

    @Override protected void onCreate(Bundle savedState) {
        super.onCreate(savedState);
        setContentView(R.layout.daybook);
        opened = savedState != null && savedState.getBoolean("opened");
        final TextView status = findViewById(R.id.status);
        final Button action = findViewById(R.id.open_page);
        update(status, action);
        action.setOnClickListener(v -> {
            opened = !opened;
            update(status, action);
        });
    }

    @Override protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        state.putBoolean("opened", opened);
    }

    private void update(TextView status, Button action) {
        status.setText(opened ? R.string.page_opened : R.string.page_closed);
        action.setText(opened ? R.string.close_page : R.string.open_page);
    }
}
