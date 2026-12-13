package org.apkbridge.fixture;

import android.app.Activity;
import android.graphics.Color;
import android.os.Bundle;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;

public final class CounterActivity extends Activity {
    private int px(int unit) { return Math.round(unit * getResources().getDisplayMetrics().density); }
    private TextView text(String value, int color, int sp) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextColor(color);
        view.setTextSize(sp);
        view.setGravity(Gravity.CENTER);
        return view;
    }
    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        try (BufferedReader source = new BufferedReader(new InputStreamReader(
                 getResources().openRawResource(R.raw.board), StandardCharsets.US_ASCII))) {
            String[] h = source.readLine().split("\\|");
            LinearLayout root = new LinearLayout(this);
            root.setOrientation(LinearLayout.VERTICAL);
            root.setBackgroundColor(Color.parseColor(h[2]));
            int pad = px(Integer.parseInt(h[3]));
            int gap = px(Integer.parseInt(h[4]));
            root.setPadding(pad,pad,pad,pad);
            root.addView(text(h[1], Color.rgb(115,126,142), 20), new LinearLayout.LayoutParams(-1,px(48)));
            LinearLayout panels = new LinearLayout(this);
            panels.setOrientation(LinearLayout.HORIZONTAL);
            root.addView(panels, new LinearLayout.LayoutParams(-1,px(206)));
            LinearLayout controls = null;
            TextView score = null;
            int[] current = null;
            java.util.ArrayList<int[]> values = new java.util.ArrayList<>();
            java.util.ArrayList<TextView> scores = new java.util.ArrayList<>();
            java.util.ArrayList<String> names = new java.util.ArrayList<>();
            int[] rounds = {0}, round = {1};
            int panelIndex = 0;
            for (String line; (line = source.readLine()) != null;) {
                String[] fields = line.split("\\|");
                if (fields[0].equals("match")) {
                    rounds[0] = Integer.parseInt(fields[1]);
                } else if (fields[0].equals("panel")) {
                    LinearLayout panel = new LinearLayout(this);
                    panel.setOrientation(LinearLayout.VERTICAL);
                    panel.setBackgroundColor(Color.parseColor(fields[2]));
                    panel.setPadding(px(10),px(10),px(10),px(10));
                    LinearLayout.LayoutParams placement = new LinearLayout.LayoutParams(0,-1,1);
                    if (panelIndex++ != 0) placement.leftMargin = gap;
                    panels.addView(panel,placement);
                    int foreground = Color.parseColor(fields[3]);
                    panel.addView(text(fields[1],foreground,16),new LinearLayout.LayoutParams(-1,px(38)));
                    current = new int[]{Integer.parseInt(fields[5])};
                    score = text(Integer.toString(current[0]),foreground,Integer.parseInt(fields[4]));
                    values.add(current); scores.add(score); names.add(fields[1]);
                    panel.addView(score,new LinearLayout.LayoutParams(-1,px(70)));
                    controls = new LinearLayout(this);
                    panel.addView(controls,new LinearLayout.LayoutParams(-1,px(52)));
                } else if (fields[0].equals("control")) {
                    Button action = new Button(this);
                    action.setText(fields[1]);
                    action.setAllCaps(false);
                    int delta = Integer.parseInt(fields[2]);
                    int[] teamValue = current;
                    TextView teamLabel = score;
                    action.setOnClickListener(view -> {
                        teamValue[0] = rounds[0] == 0 ? ScoreMath.apply(teamValue[0], delta)
                                : ScoreMath.activeScore(teamValue[0], delta, round[0], rounds[0]);
                        teamLabel.setText(Integer.toString(teamValue[0]));
                    });
                    controls.addView(action,new LinearLayout.LayoutParams(0,-1,1));
                }
            }
            if (rounds[0] > 0) {
                TextView status = text("Round 1 / " + rounds[0], Color.rgb(115,126,142), 17);
                root.addView(status);
                TextView history = text("No completed rounds", Color.rgb(115,126,142), 15);
                root.addView(history);
                StringBuilder rows = new StringBuilder();
                Button next = new Button(this);
                next.setText("Finish round"); next.setAllCaps(false);
                next.setOnClickListener(v -> {
                    if (round[0] > rounds[0]) return;
                    int a = values.get(0)[0], b = values.get(1)[0];
                    int winner = ScoreMath.winner(a,b);
                    if (rows.length() > 0) rows.append('\n');
                    rows.append("Round ").append(round[0]).append(": ").append(a).append(" - ").append(b)
                        .append(" | ").append(winner == 0 ? "Draw" : names.get(winner-1));
                    history.setText(rows);
                    if (++round[0] > rounds[0]) {
                        status.setText("Match complete");
                        next.setEnabled(false);
                    } else {
                        status.setText("Round " + round[0] + " / " + rounds[0]);
                        for (int i=0;i<scores.size();++i) { values.get(i)[0]=0; scores.get(i).setText("0"); }
                    }
                });
                root.addView(next);
                Button reset = new Button(this);
                reset.setText("New match"); reset.setAllCaps(false);
                reset.setOnClickListener(v -> {
                    round[0]=1; rows.setLength(0); next.setEnabled(true);
                    for (int i=0;i<scores.size();++i) { values.get(i)[0]=0; scores.get(i).setText("0"); }
                    status.setText("Round 1 / " + rounds[0]); history.setText("No completed rounds");
                });
                root.addView(reset);
            }
            setContentView(root);
        } catch (Exception failed) {
            throw new IllegalStateException("Could not read the scoreboard resource", failed);
        }
    }
}
