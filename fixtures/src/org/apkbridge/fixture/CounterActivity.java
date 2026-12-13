package org.apkbridge.fixture;

import android.app.Activity;
import android.os.Bundle;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.view.View;

public final class CounterActivity extends Activity implements View.OnClickListener {
    private int count;
    private TextView label;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        label = new TextView(this);
        label.setText("0");
        layout.addView(label);
        Button button = new Button(this);
        button.setText("Add");
        button.setOnClickListener(this);
        layout.addView(button);
        setContentView(layout);
    }

    @Override public void onClick(View view) {
        count = Step.next(count);
        label.setText(Integer.toString(count));
    }
}
